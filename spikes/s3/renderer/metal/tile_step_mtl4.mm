// The Apple tile-memory step (renderer/tile_step.h), on Metal 4 objects only: MTL4RenderPassDescriptor with an
// explicit tile size and memoryless multisampled attachments, MTL4RenderPipelineDescriptor for the fragment stages,
// MTL4TileRenderPipelineDescriptor for the tile kernel, one MTL4ArgumentTable shared by the vertex, fragment and
// tile stages. Sources: the macOS 27 SDK headers (MTL4RenderPass.h, MTL4TileRenderPipeline.h,
// MTL4RenderCommandEncoder.h), the Metal Shading Language Specification (2026-06-04) sections 2.11, 4.5, 5.1.9,
// 5.2.1.2, 5.5, 5.6 and 6.14, the Metal feature set tables (2026-10-23), and app/tile_probe.mm, which established
// on the M1 Max (Apple7) and the M2 Pro (Apple8) what the documents leave open:
//  * implicit imageblock: 128 bytes per sample at 4x in 16x16 tiles (131,072 bytes of tile memory); explicit
//    layout stops at 32 bytes per sample at 4x and cannot be combined with colour attachments, so the fragment
//    lists live in colour attachments read back by framebuffer fetch;
//  * a fragment that writes its own depth and fails the depth test leaves tile memory untouched, per sample, while
//    its device-memory writes stay: an overflow node is linked through the tile, so a hidden fragment's node is
//    simply never reachable;
//  * a fragment function runs its sample-independent part once per pixel and only what depends on the sample
//    (framebuffer fetch, sample id, device writes) once per sample, so shading here is at pixel rate;
//  * the debug layer checks dispatchThreadsPerTile against the tile size of the descriptor, which must be stated;
//  * at 4x a 32x16 tile works up to 32 bytes per sample only: above that the pass is accepted and returns garbage
//    or a command-buffer error, so the tile is 16x16 there;
//  * one allocation counter for the whole overflow pool is a word every core of the GPU writes for every node,
//    which is why the pool is striped by screen tile (tileStripe below).
//
// The shading language of this pass is MSL because Slang has none of: [[color(n)]] inputs, raster order groups,
// imageblocks, tile kernels. What the MSL below computes about a fragment it gets from shaders/tile_shared.slang,
// whose Slang-emitted text it is appended to.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include "../tile_step.h"

#include "app/common.h"
#include "rhi/metal/rhi_mtl4_native.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace rhi;

namespace s3 {
namespace {

constexpr uint32_t kMaxBandCount = 64;   // band counts are powers of two up to this; entry (count - 1 + band) of the params buffer

struct TileParams {
    uint32_t width, height, y0, y1;
    uint32_t nodeCapacity, edgeCapacity, pad0, pad1;
};

// Argument-table slots of the pass. Buffer 0 is the scene bind group, exactly as in every rhi pipeline.
enum : NSUInteger { kBufScene = 0, kBufParams, kBufNodeCounter, kBufNodes, kBufEdgeCounter, kBufEdgeSamples, kBufAccumOW, kBufAccumS, kBufStats };
enum : NSUInteger { kTexOpaqueDepth = 0, kTexOverlayColor, kTexOverlaySamples, kTexResolvedOW, kTexResolvedS, kTexEdgeIndex, kTexEntity };

uint16_t floatToHalf(float f) {   // round to nearest even, as the GPU converts a float colour to an RGBA16Float texel
    uint32_t x;
    memcpy(&x, &f, 4);
    const uint32_t sign = (x >> 16) & 0x8000u, m = x & 0x7FFFFFu;
    const int e = int((x >> 23) & 0xFFu) - 112;
    if (e >= 31) return uint16_t(sign | 0x7C00u);
    if (e <= 0) {
        if (e < -10) return uint16_t(sign);
        const uint32_t mm = m | 0x800000u, shift = uint32_t(14 - e);
        uint32_t h = mm >> shift;
        const uint32_t rem = mm & ((1u << shift) - 1u), halfway = 1u << (shift - 1u);
        if (rem > halfway || (rem == halfway && (h & 1u))) h++;
        return uint16_t(sign | h);
    }
    uint32_t h = (uint32_t(e) << 10) | (m >> 13);
    const uint32_t rem = m & 0x1FFFu;
    if (rem > 0x1000u || (rem == 0x1000u && (h & 1u))) h++;
    return uint16_t(sign | h);
}

// ---- the hand-written MSL ------------------------------------------------------------------------------------------
// Storage and plumbing only. Names ending in _0 are functions and types of the Slang-emitted text this is appended to.
const char* kMslCommon = R"msl(
// ===================================== hand-written: the Apple tile-memory pass =====================================
#line 1 "tile_step_mtl4.mm (hand-written MSL)"
#include <metal_imageblocks>

struct TileParams { uint width; uint height; uint y0; uint y1; uint nodeCapacity; uint edgeCapacity; uint pad0; uint pad1; };

// vsMesh's outputs (scene.slang, VSOut), matched by their user() names.
struct TileVaryings {
    float4 clip [[user(CLIPPOS)]];
    float3 worldPos [[user(WORLDPOS)]];
    float3 nrm [[user(NORMAL)]];
    float2 uv [[user(TEXCOORD)]];
    uint drawIdx [[user(DRAWIDX), flat]];
    uint aux [[user(AUX), flat]];
};

struct TileFrag { float z; uint key; uint rg; uint ba; };   // key = draw id << 16 | sub-id; colour = four halves

// "a is in front of b": nearer depth (reversed Z), then the higher (draw id, sub-id), then, for coinciding fragments of
// one key, the larger colour words (abuffer_resolve.slang, inFront). A total order on distinct fragments, so the
// result does not depend on the order in which fragments reached the tile or the overflow list.
static inline bool tileInFront(TileFrag a, TileFrag b) {
    if (a.z != b.z) return a.z > b.z;
    if (a.key != b.key) return a.key > b.key;
    if (a.ba != b.ba) return a.ba > b.ba;
    return a.rg > b.rg;
}
static inline bool tileSameKey(TileFrag a, TileFrag b) { return a.z == b.z && a.key == b.key; }
static inline TileFrag tileSlot(uint4 w) { TileFrag f; f.z = as_type<float>(w.x); f.key = w.y; f.rg = w.z; f.ba = w.w; return f; }
static inline uint4 tileWords(TileFrag f) { return uint4(as_type<uint>(f.z), f.key, f.rg, f.ba); }
// A sample's overflow list is a chain of blocks in device memory: word 0 = the next block, then TILE_BLOCK
// fragments of four words (TILE_BLOCK = 1, the default, is a plain linked list). A block belongs to one sample and
// is reached only through that sample's head in the tile, so nothing but the allocation counters is shared between
// samples. The first block of a stripe is never allocated: a head of 0 means "no overflow".
#define TILE_BLOCK_WORDS (1u + 4u * uint(TILE_BLOCK))
static inline TileFrag tileBlockFrag(const device uint* block, uint i) {
    const device uint* p = block + 1u + i * 4u;
    TileFrag f; f.z = as_type<float>(p[0]); f.key = p[1]; f.rg = p[2]; f.ba = p[3];
    return f;
}
// Appends a fragment to a sample's overflow list: `slot` is the fragment's position in the newest block (0 opens a
// new block, taken from the pixel's allocation stripe). Returns the head afterwards; when the stripe is exhausted
// the head stays, and the stripe's counter, which then exceeds its capacity, tells the renderer to redo the work in
// more bands.
static inline uint tilePush(TileFrag f, uint head, uint slot, device atomic_uint* counter, device uint* nodes, uint capacity, uint stripe) {
    uint blk = head;
    if (slot == 0u) {
        const uint cap = capacity / uint(TILE_STRIPES);
        const uint local = atomic_fetch_add_explicit(counter + stripe * 16u, 1u, memory_order_relaxed) + 1u;
        if (local >= cap) return head;
        blk = stripe * cap + local;
        nodes[blk * TILE_BLOCK_WORDS] = head;
    }
    device uint* p = nodes + blk * TILE_BLOCK_WORDS + 1u + slot * 4u;
    p[0] = as_type<uint>(f.z); p[1] = f.key; p[2] = f.rg; p[3] = f.ba;
    return blk;
}

// The allocation stripe of a pixel. One counter for the whole pool is a word every core of the GPU writes for every
// block: on the M1 Max that alone cost a third of the 12-layer fixture's frame at K = 1. A 16x16 screen tile
// allocates from one stripe (its counter stays in the cache of the core shading the tile; striping by pixel is
// far worse than no striping), neighbouring tiles from different stripes, and every stripe gets tiles from all
// over the screen, so the stripes fill evenly.
static inline uint tileStripe(float2 pos) { return ((uint(pos.x) >> 4) + (uint(pos.y) >> 4) * 5u) % uint(TILE_STRIPES); }

struct TileAcc { float4 scene; float4 display; uint frontKey; bool any; };
static inline void tileUnderFrag(thread TileAcc& o, TileFrag f, KernelContext_0 thread* kc) {
    tileUnder_0(f.key, f.rg, f.ba, &o.scene, &o.display, kc);
    if (!o.any) { o.frontKey = f.key; o.any = true; }
}

// One sample's exact resolve: the fragments in the tile slots and in the overflow list, sorted front to back,
// coinciding fragments of one key counted once, composited under one another. Same algorithm and bounds as
// abuffer_resolve.slang (lists up to TILE_LOCAL sorted in registers, longer ones by repeated selection).
// headCount = fragments in the newest block.
static TileAcc tileResolveList(array<uint4, TILE_K> slots, uint inTile, uint head, uint headCount, const device uint* nodes, KernelContext_0 thread* kc) {
    TileAcc o; o.scene = float4(0.0f); o.display = float4(0.0f); o.frontKey = 0u; o.any = false;
    if (inTile == 0u) return o;
    TileFrag local[TILE_LOCAL];
    int n = 0;
    for (uint i = 0u; i < inTile; ++i) {
        TileFrag f = tileSlot(slots[i]);
        int j = n;
        while (j > 0 && tileInFront(f, local[j - 1])) { local[j] = local[j - 1]; --j; }
        local[j] = f;
        ++n;
    }
    bool longList = false;
    uint cur = head, count = headCount;
    for (int guard = 0; guard < TILE_MAX_WALK && cur != 0u && !longList;) {
        const device uint* block = nodes + cur * TILE_BLOCK_WORDS;
        for (uint i = 0u; i < count; ++i, ++guard) {
            if (n == TILE_LOCAL) { longList = true; break; }
            TileFrag f = tileBlockFrag(block, i);
            int j = n;
            while (j > 0 && tileInFront(f, local[j - 1])) { local[j] = local[j - 1]; --j; }
            local[j] = f;
            ++n;
        }
        cur = block[0];
        count = uint(TILE_BLOCK);
    }
    if (!longList) {
        for (int k = 0; k < n; ++k) {
            if (k > 0 && tileSameKey(local[k], local[k - 1])) continue;
            tileUnderFrag(o, local[k], kc);
        }
        return o;
    }
    TileFrag last; last.z = 2.0f; last.key = 0xFFFFFFFFu; last.rg = 0xFFFFFFFFu; last.ba = 0xFFFFFFFFu;
    for (int layer = 0; layer < TILE_MAX_WALK; ++layer) {
        TileFrag best = last;
        bool found = false;
        for (uint i = 0u; i < inTile; ++i) {
            TileFrag f = tileSlot(slots[i]);
            if (!tileInFront(last, f) || (layer > 0 && tileSameKey(f, last))) continue;
            if (!found || tileInFront(f, best)) { best = f; found = true; }
        }
        cur = head;
        count = headCount;
        for (int guard = 0; guard < TILE_MAX_WALK && cur != 0u;) {
            const device uint* block = nodes + cur * TILE_BLOCK_WORDS;
            for (uint i = 0u; i < count; ++i, ++guard) {
                TileFrag f = tileBlockFrag(block, i);
                if (!tileInFront(last, f) || (layer > 0 && tileSameKey(f, last))) continue;
                if (!found || tileInFront(f, best)) { best = f; found = true; }
            }
            cur = block[0];
            count = uint(TILE_BLOCK);
        }
        if (!found) break;
        tileUnderFrag(o, best, kc);
        last = best;
    }
    return o;
}
)msl";

// One-pass modes. Attachment 0 is the header (opaque radiance rg, opaque radiance b | opaque draw << 16, fragments
// arrived, overflow head); attachments 1..K are the slots.
const char* kMslOnePass = R"msl(
// Opaque geometry: pixel rate, no framebuffer read. Resets the sample's list.
struct TileOpaqueOut { uint4 h [[color(0)]]; };
[[fragment]] TileOpaqueOut fsTileOpaque(TileVaryings in [[stage_in]], bool front [[front_facing]], SceneParams_default_0 constant* gScene [[buffer(0)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene;
    float2 ems = fwidth(in.uv);
    uint2 w = tileOpaque_0(in.clip, in.worldPos, in.nrm, in.uv, in.drawIdx, in.aux, front, ems, TILE_STORE_TOWARD_ZERO != 0, &kc);
    TileOpaqueOut o; o.h = uint4(w.x, w.y, 0u, 0u);
    return o;
}

// Translucent geometry. Shading and the depth plane are sample-independent and run once per pixel; the tail runs
// per sample: the sample's depth goes out as the fragment depth, and the depth test (GreaterEqual against the
// opaque depth, no write) is the same comparison every other technique makes in its shader. A sample that fails it
// keeps its tile contents, so neither its slot nor its link to a node it may have written exists afterwards.
[[fragment]] TileFbOut fsTileBuild(TileVaryings in [[stage_in]], bool front [[front_facing]], uint sid [[sample_id]], float4 pos [[position]], TileFbIn fb,
                                   SceneParams_default_0 constant* gScene [[buffer(0)]], constant TileParams& tp [[buffer(1)]],
                                   device atomic_uint* nodeCounter [[buffer(2)]], device uint* nodes [[buffer(3)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene;
    float2 ems = fwidth(in.uv);
    thread float2 slope;
    float zc = tileDepthPlane_0(in.clip, floor(pos.xy) + float2(0.5f), &slope, &kc);
    uint3 t = tileTranslucent_0(in.clip, in.worldPos, in.nrm, in.uv, in.drawIdx, in.aux, front, ems, &kc);
    TileFrag f; f.z = tileSampleDepth_0(zc, slope, int(sid)); f.key = t.x; f.rg = t.y; f.ba = t.z;
    TileFbOut o;
    o.depth = f.z;
    uint n = fb.h.z, head = fb.h.w;
    const uint ovSlot = n >= uint(TILE_K) ? (n - uint(TILE_K)) % uint(TILE_BLOCK) : 0u;   // position in the newest block
    TILE_APPEND
    o.h = uint4(fb.h.x, fb.h.y, n + 1u, head);
    return o;
}

// The tile kernel: one thread per pixel, after every fragment of the tile. Per sample the exact transparency
// resolve; over the four samples the correlated 3D resolve of root I4; then, by build, the stored representation
// (resolved targets and the unresolved-sample store) and/or the Screen composite and the shutter accumulation.
kernel void tkTileResolve(imageblock<TileBlk, imageblock_layout_implicit> blk, ushort2 lid [[thread_position_in_threadgroup]], ushort2 gid [[thread_position_in_grid]],
                          SceneParams_default_0 constant* gScene [[buffer(0)]], constant TileParams& tp [[buffer(1)]], const device uint* nodes [[buffer(3)]],
                          device atomic_uint* edgeCounter [[buffer(4)]], device uint* edgeSamples [[buffer(5)]],
                          device float4* accumOW [[buffer(6)]], device float4* accumS [[buffer(7)]], device atomic_uint* stats [[buffer(8)]],
                          texture2d<float> overlayColor [[texture(1)]], texture2d_ms<float> overlaySamples [[texture(2)]],
                          texture2d<float, access::write> resolvedOW [[texture(3)]], texture2d<float, access::write> resolvedS [[texture(4)]],
                          texture2d<uint, access::write> edgeIndex [[texture(5)]], texture2d<uint, access::write> entityOut [[texture(6)]]) {
    if (gid.x >= tp.width || gid.y < tp.y0 || gid.y >= tp.y1) return;
    thread KernelContext_0 kc; kc.gScene_0 = gScene;
    const uint2 p = uint2(gid);
    thread float4 sumO = float4(0.0f);
    thread float3 sumS = float3(0.0f);
    uint4 e[4];
    float4 o0 = float4(0.0f);
    float3 L0 = float3(0.0f);
    bool differ = false;
    uint maxN = 0u, entity = 0u;
    for (ushort s = 0; s < 4; ++s) {
        TileBlk f = blk.read(lid, s, imageblock_data_rate::sample);
        const uint n = f.h.z;
        array<uint4, TILE_K> slots = TILE_SLOT_ARRAY;
        const uint headCount = n > uint(TILE_K) ? (n - uint(TILE_K) - 1u) % uint(TILE_BLOCK) + 1u : 0u;
        TileAcc a = tileResolveList(slots, min(n, uint(TILE_K)), f.h.w, headCount, nodes, &kc);
        float4 d = tileAsHalf4_0(a.display, TILE_STORE_TOWARD_ZERO != 0), sc = tileAsHalf4_0(a.scene, TILE_STORE_TOWARD_ZERO != 0);
        float3 L = tileResolveSample_0(d, sc, f.h.x, f.h.y, &sumO, &sumS);
        e[s] = tileEdgeWords_0(d, L);
        if (s == 0) {
            o0 = d; L0 = L;
            const uint opaqueDraw = f.h.y >> 16;
            entity = a.any ? tileDrawMeta_0(a.frontKey >> 16, &kc).y : (opaqueDraw != 0xFFFFu ? tileDrawMeta_0(opaqueDraw, &kc).y : 0u);
        } else if (any(d != o0) || any(L != L0)) differ = true;
        maxN = max(maxN, n);
    }
    const float4 ow = tileResolvedOW_0(sumO, TILE_STORE_TOWARD_ZERO != 0);
    const float3 S3 = tileResolvedS_0(sumS, TILE_STORE_TOWARD_ZERO != 0);
    uint edge = 0u;
#if TILE_STORED
    if (differ) {
        uint idx = atomic_fetch_add_explicit(edgeCounter, 1u, memory_order_relaxed);
        if (idx < tp.edgeCapacity) {
            device uint* w = edgeSamples + idx * 16u;
            for (uint s = 0u; s < 4u; ++s) { w[s * 4u] = e[s].x; w[s * 4u + 1u] = e[s].y; w[s * 4u + 2u] = e[s].z; w[s * 4u + 3u] = e[s].w; }
            edge = idx + 1u;
        }
    }
    resolvedOW.write(ow, p);
    resolvedS.write(float4(S3, 1.0f), p);
    edgeIndex.write(uint4(edge), p);
    const bool unresolved = edge != 0u;
#else
    if (differ) atomic_fetch_add_explicit(edgeCounter, 1u, memory_order_relaxed);   // the count only
    const bool unresolved = differ;
#endif
    entityOut.write(uint4(entity), p);
#if TILE_COMPOSITE
    const float4 ov = overlayColor.read(p);
    float4 b;
    for (uint s = 0u; s < 4u; ++s) b[s] = overlaySamples.read(p, s).x;
    thread float3 outS;
    const float4 outOW = tileComposite_0(ov, b, unresolved, ow, S3, e[0], e[1], e[2], e[3], &outS);
    const uint cell = uint(gid.y) * tp.width + uint(gid.x);
    accumOW[cell] += outOW;
    accumS[cell] += float4(outS, 1.0f);
#endif
    if (maxN > atomic_load_explicit(stats, memory_order_relaxed)) atomic_fetch_max_explicit(stats, maxN, memory_order_relaxed);
}
)msl";

// Store mode. Attachments 0 and 1 are the accumulation targets, 2 is the frontmost key and, while the lists are
// built, the sample's (fragments in the tile: 3 bits | fragments in the newest overflow block modulo TILE_BLOCK:
// 3 bits | overflow head: 26 bits); 3..3+K-1 the slots.
const char* kMslStore = R"msl(
// Translucent geometry, tested against the opaque depth texture in the shader as abuffer.slang does. Once per pixel:
// the depth plane, whether any covered sample is visible, and shading only if one is. Per sample: test and append.
[[fragment]] TileSbOut fsTileBuildStore(TileVaryings in [[stage_in]], bool front [[front_facing]], uint sid [[sample_id]], uint coverage [[sample_mask]],
                                        float4 pos [[position]], TileSbIn fb,
                                        SceneParams_default_0 constant* gScene [[buffer(0)]], constant TileParams& tp [[buffer(1)]],
                                        device atomic_uint* nodeCounter [[buffer(2)]], device uint* nodes [[buffer(3)]],
                                        texture2d_ms<float, access::read> opaqueDepth [[texture(0)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene;
    float2 ems = fwidth(in.uv);
    thread float2 slope;
    float zc = tileDepthPlane_0(in.clip, floor(pos.xy) + float2(0.5f), &slope, &kc);
    const uint2 p = uint2(pos.xy);
    bool anyVisible = false;
    for (uint s = 0u; s < 4u; ++s)
        if (((coverage >> s) & 1u) != 0u && tileSampleDepth_0(zc, slope, int(s)) >= opaqueDepth.read(p, s).x) anyVisible = true;
    uint3 t = uint3(0u);
    if (anyVisible) t = tileTranslucent_0(in.clip, in.worldPos, in.nrm, in.uv, in.drawIdx, in.aux, front, ems, &kc);
    TileFrag f; f.z = tileSampleDepth_0(zc, slope, int(sid)); f.key = t.x; f.rg = t.y; f.ba = t.z;
    TileSbOut o;
    TILE_PASS_THROUGH
    const uint word = uint(fb.k.x) | (uint(fb.k.y) << 16);
    uint n = word & 7u, head = word >> 6;
    const uint ovSlot = (word >> 3) & 7u;
    if (f.z >= opaqueDepth.read(p, sid).x) {
        TILE_APPEND
        const uint fill = n >= uint(TILE_K) ? (ovSlot + 1u) % uint(TILE_BLOCK) : 0u;
        const uint w2 = min(n + 1u, uint(TILE_K)) | (fill << 3) | (head << 6);
        o.k = uint2(w2 & 0xFFFFu, w2 >> 16);
    }
    return o;
}

// The per-sample resolve as a fullscreen fragment function: reads the list by framebuffer fetch and writes what
// every transparency technique writes (abuffer_resolve.slang, AOut).
struct TileSrOut { float4 scene [[color(0)]]; float4 display [[color(1)]]; uint2 key [[color(2)]]; };
[[fragment]] TileSrOut fsTileResolveStore(TileSbIn fb, SceneParams_default_0 constant* gScene [[buffer(0)]], const device uint* nodes [[buffer(3)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene;
    const uint word = uint(fb.k.x) | (uint(fb.k.y) << 16);
    array<uint4, TILE_K> slots = TILE_SLOT_ARRAY_FB;
    const uint fill = (word >> 3) & 7u;
    TileAcc a = tileResolveList(slots, word & 7u, word >> 6, fill == 0u ? uint(TILE_BLOCK) : fill, nodes, &kc);
    TileSrOut o;
    o.scene = a.scene;
    o.display = a.display;
    o.key = a.any ? uint2(a.frontKey >> 16, a.frontKey & 0xFFFFu) : uint2(0xFFFFu, 0u);
    return o;
}
)msl";

std::string num(uint32_t v) { return std::to_string(v); }

// The append step, spelled out for K slots: `fb.s<i>` are the fetched slots, `o.s<i>` the outputs, n the number of
// fragments that arrived, head the overflow head (both updated). Two eviction policies; both are exact.
std::string appendCode(uint32_t K, bool nearest) {
    std::string s = "{\n";
    if (!nearest) {
        // The first K to arrive stay; a later one goes to the overflow list.
        for (uint32_t i = 0; i < K; ++i) s += "        o.s" + num(i) + " = n == " + num(i) + "u ? tileWords(f) : fb.s" + num(i) + ";\n";
        s += "        if (n >= " + num(K) + "u) head = tilePush(f, head, ovSlot, nodeCounter, nodes, tp.nodeCapacity, tileStripe(pos.xy));\n";
    } else {
        // The nearest K stay: when the slots are taken, the farthest of the K + 1 goes to the overflow list.
        s += "        uint4 w[" + num(K) + "] = {";
        for (uint32_t i = 0; i < K; ++i) s += std::string(i ? ", " : "") + "fb.s" + num(i);
        s += "};\n";
        s += "        if (n < " + num(K) + "u) { w[n] = tileWords(f); }\n"
             "        else {\n"
             "            uint far = 0u;\n"
             "            for (uint i = 1u; i < " + num(K) + "u; ++i) if (tileInFront(tileSlot(w[far]), tileSlot(w[i]))) far = i;\n"
             "            TileFrag out = f;\n"
             "            if (tileInFront(f, tileSlot(w[far]))) { out = tileSlot(w[far]); w[far] = tileWords(f); }\n"
             "            head = tilePush(out, head, ovSlot, nodeCounter, nodes, tp.nodeCapacity, tileStripe(pos.xy));\n"
             "        }\n";
        for (uint32_t i = 0; i < K; ++i) s += "        o.s" + num(i) + " = w[" + num(i) + "];\n";
    }
    s += "    }";
    return s;
}

void replaceAll(std::string& s, const std::string& from, const std::string& to) {
    for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) s.replace(at, from.size(), to);
}

std::string buildMsl(const std::string& shared, TileMode mode, uint32_t K, uint32_t block, uint32_t stripes, bool nearest, bool stored, bool composite) {
    // Where the store-then-resolve path stores a float in an RGBA16Float attachment, the one-pass modes round it to a
    // half themselves, and by default the way this GPU's attachment store does (toward zero), so that their frames
    // equal the A-buffer's bit for bit. S3_TILE_ROUND_NEAREST=1 rounds to nearest even instead (what a renderer
    // without the other path to agree with would do).
    const bool towardZero = getenv("S3_TILE_ROUND_NEAREST") == nullptr;
    std::string defs = "#define TILE_K " + num(K) + "\n#define TILE_LOCAL 16\n#define TILE_MAX_WALK 4096\n#define TILE_STORED " + num(stored) + "\n#define TILE_COMPOSITE " + num(composite) +
                       "\n#define TILE_STORE_TOWARD_ZERO " + num(towardZero) + "\n#define TILE_BLOCK " + num(block) + "\n#define TILE_STRIPES " + num(stripes) + "\n";
    std::string structs, body;
    std::string slotArray = "{", slotArrayFb = "{";
    for (uint32_t i = 0; i < K; ++i) {
        slotArray += std::string(i ? ", " : "") + "f.s" + num(i);
        slotArrayFb += std::string(i ? ", " : "") + "fb.s" + num(i);
    }
    slotArray += "}";
    slotArrayFb += "}";
    if (mode == TileMode::Store) {
        std::string in = "struct TileSbIn { uint2 k [[color(2), raster_order_group(0)]];", out = "struct TileSbOut { uint2 k [[color(2)]];", pass = "o.k = fb.k;";
        for (uint32_t i = 0; i < K; ++i) {
            in += " uint4 s" + num(i) + " [[color(" + num(3 + i) + "), raster_order_group(0)]];";
            out += " uint4 s" + num(i) + " [[color(" + num(3 + i) + ")]];";
            pass += " o.s" + num(i) + " = fb.s" + num(i) + ";";
        }
        structs = in + " };\n" + out + " };\n";
        body = kMslStore;
        replaceAll(body, "TILE_PASS_THROUGH", pass);
    } else {
        std::string in = "struct TileFbIn { uint4 h [[color(0), raster_order_group(0)]];", out = "struct TileFbOut { uint4 h [[color(0)]];", blk = "struct TileBlk { uint4 h [[color(0)]];";
        for (uint32_t i = 0; i < K; ++i) {
            in += " uint4 s" + num(i) + " [[color(" + num(1 + i) + "), raster_order_group(0)]];";
            out += " uint4 s" + num(i) + " [[color(" + num(1 + i) + ")]];";
            blk += " uint4 s" + num(i) + " [[color(" + num(1 + i) + ")]];";
        }
        structs = in + " };\n" + out + " float depth [[depth(any)]]; };\n" + blk + " };\n";
        body = kMslOnePass;
    }
    replaceAll(body, "TILE_APPEND", appendCode(K, nearest));
    replaceAll(body, "TILE_SLOT_ARRAY_FB", slotArrayFb);
    replaceAll(body, "TILE_SLOT_ARRAY", slotArray);
    return defs + shared + kMslCommon + structs + body;
}

class MtlTileStep final : public TileStep {
public:
    Device* dev;
    TileStepDesc d;
    uint32_t K = 0, tileW = 16, tileH = 16, bytes = 0;
    bool ok = true;
    id<MTLDevice> device;
    id<MTLLibrary> library;
    id<MTLRenderPipelineState> pOpaque, pBuild, pResolveFsq, pKernel;
    id<MTLDepthStencilState> dsOpaque, dsBuild, dsNone;
    id<MTL4ArgumentTable> table;
    std::vector<id<MTLTexture>> local;   // memoryless attachments, in attachment order after the stored ones
    id<MTLTexture> depth;
    id<MTLBuffer> params;
    std::vector<MTLPixelFormat> formats;

    MtlTileStep(Device* dv, const TileStepDesc& desc) : dev(dv), d(desc) {
        device = mtl4::device(dev);
        const bool store = d.mode == TileMode::Store;
        // Slots are read and rewritten by every fragment of the sample, so more of them is not faster: the default
        // keeps the pass at 64 bytes per sample or less, above which the M2 Pro slows down sharply (notes/apple-tile.md).
        const uint32_t maxK = store ? 5 : 7;
        K = d.k == 0 ? (store ? 2 : 1) : std::min(d.k, maxK);
        if (![device supportsFamily:MTLGPUFamilyApple4] || !device.areRasterOrderGroupsSupported) { fail("this device has no tile shaders, imageblocks or raster order groups"); return; }

        // Attachments and the tile size they allow at 4x. A 16x16 tile holds up to 128 bytes per sample (131,072 bytes
        // of tile memory). A 32x16 tile works up to 32 bytes per sample only: beyond that the debug layer still accepts
        // the descriptor (its one check is the 131,072 total) and the pass then returns garbage or a GPU error
        // (tile_probe implicit 3 4 3216, on the M1 Max and the M2 Pro alike).
        if (store) formats = {MTLPixelFormatRGBA16Float, MTLPixelFormatRGBA16Float, MTLPixelFormatRG16Uint};
        else formats = {MTLPixelFormatRGBA32Uint};
        bytes = store ? 20 : 16;
        for (uint32_t i = 0; i < K; ++i) { formats.push_back(MTLPixelFormatRGBA32Uint); bytes += 16; }
        tileW = bytes <= 32 ? 32 : 16;
        tileH = 16;
        if (const char* v = getenv("S3_TILE_WIDTH")) tileW = uint32_t(atoi(v));   // experiments

        std::vector<uint8_t> shared = app::readFile(d.sharedMslPath, false);
        if (shared.empty()) { fail(("missing " + d.sharedMslPath + " (the tile pass needs the Slang-direct Metal output of tile_shared.slang)").c_str()); return; }
        const bool composite = d.mode == TileMode::Composite, stored = d.mode == TileMode::Resolve || (composite && d.writeResolved);
        const std::string src = buildMsl(std::string(shared.begin(), shared.end()), d.mode, K, d.blockFragments, std::max(1u, d.stripes), d.nearestInTile, stored, composite);
        if (getenv("S3_TILE_DUMP_MSL")) { FILE* f = fopen(getenv("S3_TILE_DUMP_MSL"), "w"); if (f) { fwrite(src.data(), 1, src.size(), f); fclose(f); } }
        MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
        ld.source = [[NSString alloc] initWithBytes:src.data() length:src.size() encoding:NSUTF8StringEncoding];
        MTLCompileOptions* co = [MTLCompileOptions new];
        co.mathMode = MTLMathModeSafe;       // as the backend compiles every Slang module
        co.preserveInvariance = YES;
        ld.options = co;
        ld.name = @"tile step";
        NSError* err = nil;
        library = [mtl4::compiler(dev) newLibraryWithDescriptor:ld error:&err];
        if (!library) { fail((std::string("the tile pass's MSL does not compile:\n") + err.localizedDescription.UTF8String).c_str()); return; }

        ShaderModule* vsMesh = d.shaders->get("vsMesh", kStageVertex);
        ShaderModule* vsFsq = d.shaders->get("vsFsq", kStageVertex);
        if (!vsMesh || !vsFsq) { ok = false; return; }
        if (store) {
            pBuild = renderPipeline(vsMesh, "fsTileBuildStore", true, 0b11111100u);
            pResolveFsq = renderPipeline(vsFsq, "fsTileResolveStore", false, 0b00000111u);
        } else {
            pOpaque = renderPipeline(vsMesh, "fsTileOpaque", true, 0b00000001u);
            pBuild = renderPipeline(vsMesh, "fsTileBuild", true, 0xFFu);
            MTL4TileRenderPipelineDescriptor* td = [MTL4TileRenderPipelineDescriptor new];
            td.label = @"tkTileResolve";
            td.tileFunctionDescriptor = fn(library, @"tkTileResolve");
            td.rasterSampleCount = 4;
            td.threadgroupSizeMatchesTileSize = YES;
            for (size_t i = 0; i < formats.size(); ++i) td.colorAttachments[i].pixelFormat = formats[i];
            pKernel = [mtl4::compiler(dev) newRenderPipelineStateWithDescriptor:td compilerTaskOptions:nil error:&err];
            if (!pKernel) fail((std::string("tile pipeline rejected: ") + err.localizedDescription.UTF8String).c_str());
        }
        if (!ok) return;

        MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
        dsNone = [device newDepthStencilStateWithDescriptor:dd];
        dd.depthCompareFunction = MTLCompareFunctionGreater;
        dd.depthWriteEnabled = YES;
        dsOpaque = [device newDepthStencilStateWithDescriptor:dd];
        dd.depthCompareFunction = MTLCompareFunctionGreaterEqual;
        dd.depthWriteEnabled = NO;
        dsBuild = [device newDepthStencilStateWithDescriptor:dd];

        MTL4ArgumentTableDescriptor* ad = [MTL4ArgumentTableDescriptor new];
        ad.maxBufferBindCount = 31;
        ad.maxTextureBindCount = 8;
        ad.maxSamplerStateBindCount = 0;
        ad.initializeBindings = YES;
        table = [device newArgumentTableWithDescriptor:ad error:&err];
        if (!table) { fail("argument table creation failed"); return; }

        for (size_t i = store ? 3 : 0; i < formats.size(); ++i) local.push_back(memoryless(formats[i]));
        if (!store) depth = memoryless(MTLPixelFormatDepth32Float);

        // One constant record per (band count, band): written once, so no submission in flight ever sees it change.
        params = [device newBufferWithLength:sizeof(TileParams) * (2 * kMaxBandCount) options:MTLResourceStorageModeShared];
        params.label = @"tile step params";
        auto* tp = static_cast<TileParams*>(params.contents);
        for (uint32_t count = 1; count <= kMaxBandCount; count *= 2)
            for (uint32_t b = 0; b < count; ++b) {
                TileParams& t = tp[count - 1 + b];
                t = {};
                t.width = d.width; t.height = d.height;
                t.y0 = uint32_t(uint64_t(d.height) * b / count);
                t.y1 = uint32_t(uint64_t(d.height) * (b + 1) / count);
                t.nodeCapacity = d.nodeCapacity; t.edgeCapacity = d.edgeCapacity;
            }
        mtl4::makeResident(dev, params);
    }

    void fail(const char* m) {
        fprintf(stderr, "[tile step] %s\n", m);
        ok = false;
    }
    static MTL4LibraryFunctionDescriptor* fn(id<MTLLibrary> lib, NSString* name) {
        MTL4LibraryFunctionDescriptor* f = [MTL4LibraryFunctionDescriptor new];
        f.library = lib;
        f.name = name;
        return f;
    }
    id<MTLTexture> memoryless(MTLPixelFormat f) {
        MTLTextureDescriptor* td = [MTLTextureDescriptor new];
        td.textureType = MTLTextureType2DMultisample;
        td.pixelFormat = f;
        td.width = d.width;
        td.height = d.height;
        td.sampleCount = 4;
        td.usage = MTLTextureUsageRenderTarget;
        td.storageMode = MTLStorageModeMemoryless;
        id<MTLTexture> t = [device newTextureWithDescriptor:td];
        if (!t) fail("memoryless attachment creation failed");
        return t;
    }
    // writeMask bit i = the function writes attachment i.
    id<MTLRenderPipelineState> renderPipeline(ShaderModule* vs, const char* fs, bool mesh, uint32_t writes) {
        MTL4RenderPipelineDescriptor* pd = [MTL4RenderPipelineDescriptor new];
        pd.label = [NSString stringWithUTF8String:fs];
        pd.vertexFunctionDescriptor = fn(mtl4::library(vs), mtl4::entryPoint(vs));
        pd.fragmentFunctionDescriptor = fn(library, [NSString stringWithUTF8String:fs]);
        pd.rasterSampleCount = 4;
        pd.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
        if (mesh) {   // w3d::Vertex, as the renderer's mesh pipelines declare it
            const NSUInteger slot = mtl4::vertexBufferSlot(0);
            MTLVertexDescriptor* vd = [MTLVertexDescriptor new];
            vd.layouts[slot].stride = sizeof(w3d::Vertex);
            vd.layouts[slot].stepFunction = MTLVertexStepFunctionPerVertex;
            vd.layouts[slot].stepRate = 1;
            const MTLVertexFormat f[4] = {MTLVertexFormatFloat3, MTLVertexFormatFloat3, MTLVertexFormatFloat2, MTLVertexFormatUInt};
            const NSUInteger off[4] = {0, 12, 24, 32};
            for (int a = 0; a < 4; ++a) {
                vd.attributes[a].format = f[a];
                vd.attributes[a].offset = off[a];
                vd.attributes[a].bufferIndex = slot;
            }
            pd.vertexDescriptor = vd;
        }
        for (size_t i = 0; i < formats.size(); ++i) {
            pd.colorAttachments[i].pixelFormat = formats[i];
            pd.colorAttachments[i].writeMask = ((writes >> i) & 1u) ? MTLColorWriteMaskAll : MTLColorWriteMaskNone;
        }
        NSError* err = nil;
        id<MTLRenderPipelineState> p = [mtl4::compiler(dev) newRenderPipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&err];
        if (!p) fail((std::string("render pipeline '") + fs + "' rejected: " + err.localizedDescription.UTF8String).c_str());
        return p;
    }

    void drawList(id<MTL4RenderCommandEncoder> re, bool translucent) {
        const auto& L = *d.list;
        id<MTLBuffer> ib = mtl4::buffer(d.indices);
        for (uint32_t i = 0; i < L.draws.size(); ++i) {
            const w3d::Draw& dr = L.draws[i];
            if (((dr.flags & w3d::kTranslucent) != 0) != translucent) continue;
            const w3d::Mesh& m = L.meshes[dr.mesh];
            [re drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                           indexCount:m.indexCount
                            indexType:MTLIndexTypeUInt32
                          indexBuffer:ib.gpuAddress + uint64_t(m.firstIndex) * 4
                    indexBufferLength:ib.length - uint64_t(m.firstIndex) * 4
                        instanceCount:1
                           baseVertex:m.baseVertex
                         baseInstance:i];
        }
    }

    void encode(CommandEncoder* e, BindGroup* scene, uint32_t band, uint32_t bandCount) override {
        const bool store = d.mode == TileMode::Store;
        const TileParams& tp = static_cast<const TileParams*>(params.contents)[bandCount - 1 + band];
        MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
        pd.tileWidth = tileW;      // stated, not left to Metal: the tile kernel is dispatched with this size
        pd.tileHeight = tileH;
        size_t at = 0;
        if (store) {
            Texture* stored[3] = {d.accScene, d.accDisplay, d.frontKey};
            for (; at < 3; ++at) {
                MTLRenderPassColorAttachmentDescriptor* a = pd.colorAttachments[at];
                a.texture = mtl4::texture(stored[at]);
                a.loadAction = band == 0 ? MTLLoadActionClear : MTLLoadActionLoad;
                a.clearColor = MTLClearColorMake(0, 0, 0, 0);   // the key attachment starts as (0 fragments, no overflow)
                a.storeAction = MTLStoreActionStore;
            }
        }
        for (size_t i = 0; i < local.size(); ++i, ++at) {
            MTLRenderPassColorAttachmentDescriptor* a = pd.colorAttachments[at];
            a.texture = local[i];
            a.storeAction = MTLStoreActionDontCare;
            if (!store && i == 0) {
                // The header's clear value is the background: its radiance as halves, no opaque draw, an empty list.
                const uint32_t r = floatToHalf(d.background[0]), g = floatToHalf(d.background[1]), b = floatToHalf(d.background[2]);
                a.loadAction = MTLLoadActionClear;
                a.clearColor = MTLClearColorMake(double(r | (g << 16)), double(b | (0xFFFFu << 16)), 0, 0);
            } else {
                a.loadAction = MTLLoadActionDontCare;   // a slot is read only below the sample's fragment count
            }
        }
        if (!store) {
            MTLRenderPassDepthAttachmentDescriptor* a = pd.depthAttachment;
            a.texture = depth;
            a.loadAction = MTLLoadActionClear;
            a.clearDepth = 0.0;
            a.storeAction = MTLStoreActionDontCare;
        }
        id<MTL4RenderCommandEncoder> re = [mtl4::commandBuffer(e) renderCommandEncoderWithDescriptor:pd];
        re.label = store ? @"tile transparency" : @"tile step";
        [re barrierAfterQueueStages:mtl4::barrierStages() beforeStages:MTLStageVertex | MTLStageFragment | MTLStageTile visibilityOptions:MTL4VisibilityOptionDevice];
        [re setArgumentTable:table atStages:MTLRenderStageVertex | MTLRenderStageFragment | MTLRenderStageTile];
        [table setAddress:mtl4::bindGroupAddress(scene) atIndex:kBufScene];
        [table setAddress:params.gpuAddress + sizeof(TileParams) * (bandCount - 1 + band) atIndex:kBufParams];
        [table setAddress:mtl4::buffer(d.nodeCounter).gpuAddress atIndex:kBufNodeCounter];
        [table setAddress:mtl4::buffer(d.nodes).gpuAddress atIndex:kBufNodes];
        [table setAddress:mtl4::buffer(d.vertices).gpuAddress atIndex:mtl4::vertexBufferSlot(0)];
        auto bindBuffer = [&](Buffer* b, NSUInteger slot) { if (b) [table setAddress:mtl4::buffer(b).gpuAddress atIndex:slot]; };
        auto bindTexture = [&](Texture* t, NSUInteger slot) { if (t) [table setTexture:mtl4::texture(t).gpuResourceID atIndex:slot]; };
        bindBuffer(d.edgeCounter, kBufEdgeCounter);
        bindBuffer(d.edgeSamples, kBufEdgeSamples);
        bindBuffer(d.accumOW, kBufAccumOW);
        bindBuffer(d.accumS, kBufAccumS);
        bindBuffer(d.stats, kBufStats);
        bindTexture(d.opaqueDepth, kTexOpaqueDepth);
        bindTexture(d.overlayColor, kTexOverlayColor);
        bindTexture(d.overlaySamples, kTexOverlaySamples);
        bindTexture(d.resolvedOW, kTexResolvedOW);
        bindTexture(d.resolvedS, kTexResolvedS);
        bindTexture(d.edgeIndex, kTexEdgeIndex);
        bindTexture(d.entity, kTexEntity);
        [re setCullMode:MTLCullModeNone];
        [re setFrontFacingWinding:MTLWindingCounterClockwise];
        [re setScissorRect:(MTLScissorRect){0, tp.y0, d.width, tp.y1 - tp.y0}];
        if (store) {
            [re setRenderPipelineState:pBuild];
            [re setDepthStencilState:dsNone];
            drawList(re, true);
            [re setRenderPipelineState:pResolveFsq];
            [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3 instanceCount:1 baseInstance:0];
        } else {
            [re setRenderPipelineState:pOpaque];
            [re setDepthStencilState:dsOpaque];
            drawList(re, false);
            [re setRenderPipelineState:pBuild];
            [re setDepthStencilState:dsBuild];
            drawList(re, true);
            [re setRenderPipelineState:pKernel];
            [re dispatchThreadsPerTile:MTLSizeMake(tileW, tileH, 1)];
        }
        [re endEncoding];
    }

    uint32_t k() const override { return K; }
    uint32_t tileWidth() const override { return tileW; }
    uint32_t tileHeight() const override { return tileH; }
    uint32_t bytesPerSample() const override { return bytes; }
};

} // namespace

std::unique_ptr<TileStep> createTileStep(Device* dev, const TileStepDesc& desc) {
    if (dev->caps().backend != "metal4") {
        fprintf(stderr, "[tile step] the tile-memory techniques exist on the Metal 4 backend only\n");
        return nullptr;
    }
    auto step = std::make_unique<MtlTileStep>(dev, desc);
    if (!step->ok) return nullptr;
    return step;
}

} // namespace s3
