// Tier 1's transparency variant `tile` (tier1.h; C1 FD8, FD10): S3's `tiler` (spike/s3 at 516e22b,
// renderer/metal/tile_step_mtl4.mm; findings F3, F4) on the native seam of K2.c. One Metal 4 render
// pass per band holds the opaque geometry, the translucent fragments in per-sample lists kept in tile
// memory, and a tile kernel that resolves every sample's list and the pixel into Y10; every 4x
// attachment is memoryless, so no multisampled target is stored.
//
// Facts of Metal 4 this rests on (S3 F4, app/tile_probe.mm, on the M1 Max and the M2 Pro):
//  * the implicit imageblock (colour attachments read back by framebuffer fetch) holds the lists:
//    at 4x a 16x16 tile takes 128 bytes a sample; a 32x16 tile takes 32 and, above that, is accepted
//    and returns garbage, so this pass, at 32 bytes a sample (header and one slot), uses 32x16 where
//    the tile kernel's pipeline takes 512 threads a group, else 16x16 (the size changes no output);
//  * the tile size must be stated in the pass descriptor (the debug layer checks the dispatch);
//  * a fragment that writes its depth and fails the depth test leaves its sample's tile contents
//    untouched while its device writes stay, so an overflow node is reached only through the head the
//    tile keeps, and late Z is the visibility test;
//  * a fragment function that reads its sample runs its sample-independent part once per pixel, but
//    only the part in its own body: a call it does not inline runs once per covered sample (K6.c), so
//    what fsTileBuild and fsTileCard call is a leaf of Slang's output ([ForceInline] there) and they
//    are `flatten`, so their AIR calls nothing of the module and shading is at pixel rate
//    (tier1_tile.slang, "Inlining", and tests/tile_pixel_rate.py);
//  * one allocation counter for the overflow pool is a word every core writes for every node (2.2x
//    to 3.1x on S3's 12-layer fixture), so the pool is striped by screen tile (kTileStripes).
//
// What the fragments and the kernel compute is the shared path's own Slang (shaders/tier1/
// tier1_tile.slang exports it from tier1_geometry.slang and tier1_list.slang), whose Metal output
// the MSL below is appended to and calls by its emitted names; the MSL holds storage and plumbing.
//
// Tile layout, per sample: header (opaque colour r | g << 16, opaque b | (draw + 1) << 16, fragments
// arrived, overflow head) and one slot (depth, key, colour rg, colour ba). A fragment that finds the
// slot taken goes to the sample's overflow list in device memory: nodes of five words (next, depth,
// key, rg, ba), each sample's own, taken from the stripe of its 16x16 screen tile.
//
// The tie of a translucent and an opaque fragment at one depth goes to the later draw, as the shared
// path's build decides it (tier1_build.slang, inFrontOfOpaque): the depth test is GreaterEqual
// against the opaque depth, and a translucent fragment of an earlier draw than the opaque one at its
// sample writes its depth one ulp nearer the far plane, which fails exactly where the depths tie.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <string>
#include <vector>

#include "internal.h"
#include "palladion/rhi/metal/native.h"
#include "palladion/shaders/pld_tier1_shaders.h"

namespace palladion::render::tier1::detail {

using namespace palladion::rhi;

namespace {

// Argument-table slots: buffer 0 is the scene group, as in every pipeline of the RHI.
// Buffer 1 is the card group (tier1_card.slang's gCard), which Slang hands to every entry point.
enum : NSUInteger { kBufScene = 0, kBufCard = 1, kBufStripes = 2, kBufNodes = 3, kBufCounters = 4, kBufStore = 5, kBufEntities = 6 };
enum : NSUInteger { kTexOW = 0, kTexS = 1, kTexEdge = 2, kTexEntity = 3 };

// Storage and plumbing; the names ending in _0 are the Slang module's (tier1_tile.slang).
const char* kMslOriginal = R"msl(
// ================================ hand-written: Tier 1's tile variant ================================
#line 1 "tile_mtl.mm (hand-written MSL)"
#include <metal_imageblocks>

#define TILE_STRIPES 64u
#define TILE_NODE_WORDS 5u
#define TILE_MAX_WALK 4096u
// A list of up to TILE_LOCAL fragments sorts in a thread-local array; a longer one by repeated
// selection, which walks the list again per layer. 16, S3's `tiler`: K6.d measured it free at 4 and 8
// layers and 35% faster at 12 than 8 (pixels identical), where 8 had been carried over from the resolve.
#define TILE_LOCAL 16
#define TILE_NO_DRAW 0xFFFFFFFFu

// The shading's light form (internal.h, kLightForms): 0 to 2 lights compiled in, else (-1) the loop
// over the step's count. Set when a pipeline is made, so each pipeline's code holds one form.
constant int tileLights [[function_constant(0)]];

// vsMesh's outputs, matched by their user() names.
struct TileVaryings {
    float4 clip [[user(CLIPPOS)]];
    float3 world [[user(WORLDPOS)]];
    float3 nrm [[user(NORMAL)]];
    uint draw [[user(DRAWIDX), flat]];
};

struct TileIn { uint4 h [[color(0), raster_order_group(0)]]; uint4 s0 [[color(1), raster_order_group(0)]]; };
struct TileOut { uint4 h [[color(0)]]; uint4 s0 [[color(1)]]; float depth [[depth(any)]]; };
struct TileHeader { uint4 h [[color(0)]]; };
struct TileBlk { uint4 h [[color(0)]]; uint4 s0 [[color(1)]]; };

struct TileFrag { float z; uint key; uint rg; uint ba; };
// tier1_list.slang's inFront: nearer (reversed Z), the later key, then the larger colour words.
static inline bool tileInFront(TileFrag a, TileFrag b) {
    if (a.z != b.z) return a.z > b.z;
    if (a.key != b.key) return a.key > b.key;
    if (a.ba != b.ba) return a.ba > b.ba;
    return a.rg > b.rg;
}
static inline bool tileSameKey(TileFrag a, TileFrag b) { return a.z == b.z && a.key == b.key; }
static inline TileFrag tileSlot(uint4 w) { TileFrag f; f.z = as_type<float>(w.x); f.key = w.y; f.rg = w.z; f.ba = w.w; return f; }
static inline TileFrag tileNode(const device uint* nodes, uint n) {
    const device uint* p = nodes + n * TILE_NODE_WORDS;
    TileFrag f; f.z = as_type<float>(p[1]); f.key = p[2]; f.rg = p[3]; f.ba = p[4];
    return f;
}

// The allocation stripe of a pixel: a 16x16 screen tile allocates from one stripe, neighbouring
// tiles from different ones (S3: striping by pixel is far worse than no striping).
static inline uint tileStripe(float2 pos) { return ((uint(pos.x) >> 4) + (uint(pos.y) >> 4) * 5u) % TILE_STRIPES; }

// Appends a fragment to a sample's overflow list; returns the new head. A stripe's words: [0] the
// nodes it issued, [1] and [2] the low and high words of the allocations it refused. When the stripe
// is exhausted the head stays, and the refusal, counted, makes the CPU render the frame again. As in
// tier1_abuf.slang's takeNode, a refused allocation takes its increment back, so [0] stays below the
// stripe's capacity + the invocations resident at once and never wraps to issue a node twice (K6.e).
static inline uint tilePush(uint4 w, uint head, device atomic_uint* stripes, device uint* nodes, uint capacity, float2 pos) {
    const uint stripe = tileStripe(pos);
    const uint cap = capacity / TILE_STRIPES;
    device atomic_uint* c = stripes + stripe * 16u;
    const uint old = atomic_fetch_add_explicit(c, 1u, memory_order_relaxed);
    if (old >= cap - 1u) {
        atomic_fetch_sub_explicit(c, 1u, memory_order_relaxed);
        if (atomic_fetch_add_explicit(c + 1, 1u, memory_order_relaxed) == 0xFFFFFFFFu) atomic_fetch_add_explicit(c + 2, 1u, memory_order_relaxed);
        return head;
    }
    const uint n = stripe * cap + old + 1u;
    device uint* p = nodes + n * TILE_NODE_WORDS;
    p[0] = head; p[1] = w.x; p[2] = w.y; p[3] = w.z; p[4] = w.w;
    return n;
}

// Opaque geometry: pixel rate, no framebuffer read; resets the samples it covers to an empty list
// over this surface.
[[fragment]] TileHeader fsTileOpaque(TileVaryings in [[stage_in]], bool front [[front_facing]], SceneParams_default_0 constant* gScene [[buffer(0)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene;
    uint2 w;
    if (tileLights == 0) w = tileOpaqueL0_0(in.world, in.nrm, in.draw, front, &kc);
    else if (tileLights == 1) w = tileOpaqueL1_0(in.world, in.nrm, in.draw, front, &kc);
    else if (tileLights == 2) w = tileOpaqueL2_0(in.world, in.nrm, in.draw, front, &kc);
    else w = tileOpaque_0(in.world, in.nrm, in.draw, front, &kc);
    TileHeader o; o.h = uint4(w.x, w.y, 0u, 0u);
    return o;
}

// A translucent fragment's sample (depth zs; key, colour rg, ba; of `draw`) into the tile: the
// sample's depth goes out as the fragment's depth for the test against the opaque surface, and a
// sample that fails it keeps its tile contents.
static inline TileOut tileAppend(TileIn fb, float zs, uint draw, uint3 t, device atomic_uint* stripes, device uint* nodes, float2 pos,
                                 KernelContext_0 thread* kc) {
    TileOut o;
    o.h = fb.h;
    o.s0 = fb.s0;
    const uint od = fb.h.y >> 16;
    const bool earlier = od != 0u && draw + 1u < od;  // an opaque draw later than this one owns the tie
    if (earlier && zs == 0.0f) { o.depth = 0.0f; return o; }  // nothing is behind the far plane: unchanged
    o.depth = earlier ? as_type<float>(as_type<uint>(zs) - 1u) : zs;
    const uint4 w = uint4(as_type<uint>(zs), t.x, t.y, t.z);
    const uint n = fb.h.z;
    uint head = fb.h.w;
    if (n == 0u) o.s0 = w;
    else head = tilePush(w, head, stripes, nodes, tileSize_0(kc).z, pos);
    o.h = uint4(fb.h.x, fb.h.y, n + 1u, head);
    return o;
}

// Translucent geometry. Shading and the depth plane run once per pixel, the append per sample: only
// what is inlined into the function runs at pixel rate (header).
[[fragment]] __attribute__((flatten)) TileOut fsTileBuild(TileVaryings in [[stage_in]], bool front [[front_facing]], uint sid [[sample_id]], float4 pos [[position]], TileIn fb,
                                 SceneParams_default_0 constant* gScene [[buffer(0)]], device atomic_uint* stripes [[buffer(2)]], device uint* nodes [[buffer(3)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene;
    const float nz = tileNdcZ_0(in.clip);
    const float2 slope = float2(dfdx(nz), dfdy(nz));  // here, not in a callee (tier1_tile.slang, tileCentreDepth)
    const float zc = tileCentreDepth_0(in.clip, slope, int2(pos.xy), &kc);
    uint3 t;
    if (tileLights == 0) t = tileTranslucentL0_0(pos, in.clip, in.world, in.nrm, in.draw, front, &kc);
    else if (tileLights == 1) t = tileTranslucentL1_0(pos, in.clip, in.world, in.nrm, in.draw, front, &kc);
    else if (tileLights == 2) t = tileTranslucentL2_0(pos, in.clip, in.world, in.nrm, in.draw, front, &kc);
    else t = tileTranslucent_0(pos, in.clip, in.world, in.nrm, in.draw, front, &kc);
    return tileAppend(fb, tileSampleDepth_0(zc, slope, sid), in.draw, t, stripes, nodes, pos.xy, &kc);
}

// vsTileCard's outputs (tier1_tile.slang), matched by their user() names.
struct TileCardVaryings {
    float3 world [[user(WORLDPOS)]];
    uint glyph [[user(GLYPHIDX), flat]];
    uint anchor [[user(CARDANCHOR), flat]];
    float4 xa [[user(CARDXA), flat]];
    float4 xb [[user(CARDXB), flat]];
    float4 ya [[user(CARDYA), flat]];
    float4 yb [[user(CARDYB), flat]];
    float4 wa [[user(CARDWA), flat]];
    float4 wb [[user(CARDWB), flat]];
    float4 cxy [[user(CARDCXY), flat]];
    float2 cw [[user(CARDCW), flat]];
    float4 planeA [[user(PLANEA), flat]];
    float4 planeB [[user(PLANEB), flat]];
    float4 planeC [[user(PLANEC), flat]];
};

// A card's glyph (tier1_card.slang): the coverage of the pixel's footprint, from the glyph's pixel map at the
// pixel's centre, and the depth of the card's plane (tier1_card.slang's cardDepth), the same bits for every layer of the card.
// A fragment that adds no layer (tier1_card.slang's cardLayerKept) leaves the sample as it was, as in
// tier1_card_build.slang.
[[fragment]] __attribute__((flatten)) TileOut fsTileCard(TileCardVaryings in [[stage_in]], bool front [[front_facing]], uint sid [[sample_id]], float4 pos [[position]], TileIn fb,
                                SceneParams_default_0 constant* gScene [[buffer(0)]], CardParams_default_0 constant* gCard [[buffer(1)]],
                                device atomic_uint* stripes [[buffer(2)]], device uint* nodes [[buffer(3)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene; kc.gCard_0 = gCard;
    const float3 z = tileCardDepth_0(in.planeA, in.planeB, in.planeC, in.anchor, int2(pos.xy));
    const uint4 t = tileCard_0(in.glyph, int2(pos.xy), in.xa, in.xb, in.ya, in.yb, in.wa, in.wb, in.cxy, in.cw, in.anchor, in.world, front, &kc);
    const float zs = tileSampleDepth_0(z.x, z.yz, sid);
    if (t.w == 0u) { TileOut o; o.h = fb.h; o.s0 = fb.s0; o.depth = zs; return o; }  // no layer: unchanged
    return tileAppend(fb, zs, t.x >> 16, t.xyz, stripes, nodes, pos.xy, &kc);
}

// One sample's list, sorted front to back by tileInFront, coinciding fragments of one key once,
// composited under one another (tier1_resolve.slang's compositeList's order: up to TILE_LOCAL in a
// local array, longer lists by repeated selection). Returns the layers composited.
static uint tileComposite(uint4 slot, uint n, uint head, const device uint* nodes, thread float4& ow, thread float4& st, thread uint& front,
                          KernelContext_0 thread* kc) {
    if (n == 0u) return 0u;
    uint layers = 0u;
    if (n <= uint(TILE_LOCAL)) {
        TileFrag local[TILE_LOCAL];
        int m = 0;
        TileFrag f = tileSlot(slot);
        local[m++] = f;
        for (uint cur = head; cur != 0u && m < TILE_LOCAL; cur = nodes[cur * TILE_NODE_WORDS]) {
            f = tileNode(nodes, cur);
            int j = m;
            while (j > 0 && tileInFront(f, local[j - 1])) { local[j] = local[j - 1]; --j; }
            local[j] = f;
            ++m;
        }
        for (int k = 0; k < m; ++k) {
            if (k > 0 && tileSameKey(local[k], local[k - 1])) continue;
            tileUnder_0(local[k].key, local[k].rg, local[k].ba, &ow, &st, &front, kc);
            ++layers;
        }
        return layers;
    }
    TileFrag last; last.z = 2.0f; last.key = 0xFFFFFFFFu; last.rg = 0xFFFFFFFFu; last.ba = 0xFFFFFFFFu;
    for (uint layer = 0u; layer < TILE_MAX_WALK; ++layer) {
        TileFrag best = last;
        bool found = false;
        TileFrag f = tileSlot(slot);
        if (tileInFront(last, f) && !(layer > 0u && tileSameKey(f, last))) { best = f; found = true; }
        for (uint cur = head; cur != 0u; cur = nodes[cur * TILE_NODE_WORDS]) {
            f = tileNode(nodes, cur);
            if (!tileInFront(last, f) || (layer > 0u && tileSameKey(f, last))) continue;
            if (!found || tileInFront(f, best)) { best = f; found = true; }
        }
        if (!found) break;
        tileUnder_0(best.key, best.rg, best.ba, &ow, &st, &front, kc);
        ++layers;
        last = best;
    }
    return layers;
}

// The tile kernel: one thread per pixel after every fragment of the tile. Per sample the exact
// resolve of its list over the opaque surface or the background; over the four samples Y10.
kernel void tkTileResolve(imageblock<TileBlk, imageblock_layout_implicit> blk, ushort2 lid [[thread_position_in_threadgroup]],
                          ushort2 gid [[thread_position_in_grid]], SceneParams_default_0 constant* gScene [[buffer(0)]],
                          const device uint* nodes [[buffer(3)]], device atomic_uint* counters [[buffer(4)]], device uint* store [[buffer(5)]],
                          const device uint* entities [[buffer(6)]],
                          texture2d<float, access::write> outOW [[texture(0)]], texture2d<float, access::write> outS [[texture(1)]],
                          texture2d<uint, access::write> outEdge [[texture(2)]], texture2d<uint, access::write> outEntity [[texture(3)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene;
    const uint4 size = tileSize_0(&kc), band = tileBand_0(&kc);
    if (uint(gid.x) >= size.x || uint(gid.y) < band.x || uint(gid.y) >= band.z) return;
    uint4 w[4];
    uint front0 = TILE_NO_DRAW, most = 0u;
    bool cut = false;
    for (ushort s = 0; s < 4; ++s) {
        const TileBlk f = blk.read(lid, s, imageblock_data_rate::sample);
        thread float4 ow = float4(0.0f), st = float4(0.0f, 0.0f, 0.0f, 1.0f);
        thread uint front = TILE_NO_DRAW;
        if (f.h.z > TILE_MAX_WALK) cut = true;
        else most = max(most, tileComposite(f.s0, f.h.z, f.h.w, nodes, ow, st, front, &kc));
        w[s] = tileEndStack_0(f.h.x, f.h.y, &ow, &st, &front, &kc);
        if (s == 0) front0 = front;
    }
    thread float3 sm;
    thread uint differ;
    const float4 ow = tileCombine_0(w[0], w[1], w[2], w[3], &sm, &differ);
    uint edge = 0u;
    if (differ != 0u) {
        const uint idx = atomic_fetch_add_explicit(counters, 1u, memory_order_relaxed);
        if (idx < size.w) {
            for (uint s = 0u; s < 4u; ++s) {
                device uint* e = store + (idx * 4u + s) * 4u;
                e[0] = w[s].x; e[1] = w[s].y; e[2] = w[s].z; e[3] = w[s].w;
            }
            edge = idx + 1u;
        }
    }
    if (most > 0u) atomic_fetch_max_explicit(counters + 1, most, memory_order_relaxed);
    if (cut) atomic_fetch_max_explicit(counters + 2, 1u, memory_order_relaxed);
    const uint2 p = uint2(gid);
    outOW.write(ow, p);
    outS.write(float4(sm, 0.0f), p);
    outEdge.write(uint4(edge), p);
    outEntity.write(uint4(front0 != TILE_NO_DRAW ? entities[tileEntitySlot_0(front0, &kc)] : 0u), p);
}
)msl";

const char* kMsl = R"msl(
// ================================ hand-written: Tier 1's tile variant ================================
#line 1 "tile_mtl.mm (hand-written MSL)"
#include <metal_imageblocks>

#define TILE_STRIPES 64u
#define TILE_NODE_WORDS 5u
#define TILE_MAX_WALK 4096u
// Sort short lists locally. Keep this size for long lists too: larger thread-local arrays
// can penalize every pixel even when almost none overflow.
#define TILE_LOCAL 16
#define TILE_NO_DRAW 0xFFFFFFFFu

// The shading's light form (internal.h, kLightForms): 0 to 2 lights compiled in, else (-1) the loop
// over the step's count. Set when a pipeline is made, so each pipeline's code holds one form.
constant int tileLights [[function_constant(0)]];

// vsMesh's outputs, matched by their user() names.
struct TileVaryings {
    float4 clip [[user(CLIPPOS)]];
    float3 world [[user(WORLDPOS)]];
    float3 nrm [[user(NORMAL)]];
    uint draw [[user(DRAWIDX), flat]];
};

struct TileIn { uint4 h [[color(0), raster_order_group(0)]]; uint4 s0 [[color(1), raster_order_group(0)]]; };
struct TileOut { uint4 h [[color(0)]]; uint4 s0 [[color(1)]]; float depth [[depth(any)]]; };
struct TileHeader { uint4 h [[color(0)]]; };
struct TileBlk { uint4 h [[color(0)]]; uint4 s0 [[color(1)]]; };

struct TileFrag { float z; uint key; uint rg; uint ba; };
// tier1_list.slang's inFront: nearer (reversed Z), the later key, then the larger colour words.
static inline bool tileInFront(TileFrag a, TileFrag b) {
    if (a.z != b.z) return a.z > b.z;
    if (a.key != b.key) return a.key > b.key;
    if (a.ba != b.ba) return a.ba > b.ba;
    return a.rg > b.rg;
}
static inline bool tileSameKey(TileFrag a, TileFrag b) { return a.z == b.z && a.key == b.key; }
static inline TileFrag tileSlot(uint4 w) { TileFrag f; f.z = as_type<float>(w.x); f.key = w.y; f.rg = w.z; f.ba = w.w; return f; }
static inline TileFrag tileNode(const device uint* nodes, uint n) {
    const device uint* p = nodes + n * TILE_NODE_WORDS;
    TileFrag f; f.z = as_type<float>(p[1]); f.key = p[2]; f.rg = p[3]; f.ba = p[4];
    return f;
}

// The allocation stripe of a pixel: a 16x16 screen tile allocates from one stripe, neighbouring
// tiles from different ones (S3: striping by pixel is far worse than no striping).
static inline uint tileStripe(float2 pos) { return ((uint(pos.x) >> 4) + (uint(pos.y) >> 4) * 5u) % TILE_STRIPES; }

// Appends a fragment to a sample's overflow list; returns the new head. A stripe's words: [0] the
// nodes it issued, [1] and [2] the low and high words of the allocations it refused. When the stripe
// is exhausted the head stays, and the refusal, counted, makes the CPU render the frame again. As in
// tier1_abuf.slang's takeNode, a refused allocation takes its increment back, so [0] stays below the
// stripe's capacity + the invocations resident at once and never wraps to issue a node twice (K6.e).
static inline uint tilePush(uint4 w, uint head, device atomic_uint* stripes, device uint* nodes, uint capacity, float2 pos) {
    const uint stripe = tileStripe(pos);
    const uint cap = capacity / TILE_STRIPES;
    device atomic_uint* c = stripes + stripe * 16u;
    const uint old = atomic_fetch_add_explicit(c, 1u, memory_order_relaxed);
    if (old >= cap - 1u) {
        atomic_fetch_sub_explicit(c, 1u, memory_order_relaxed);
        if (atomic_fetch_add_explicit(c + 1, 1u, memory_order_relaxed) == 0xFFFFFFFFu) atomic_fetch_add_explicit(c + 2, 1u, memory_order_relaxed);
        return head;
    }
    const uint n = stripe * cap + old + 1u;
    device uint* p = nodes + n * TILE_NODE_WORDS;
    p[0] = head; p[1] = w.x; p[2] = w.y; p[3] = w.z; p[4] = w.w;
    return n;
}

// Opaque geometry: pixel rate, no framebuffer read; resets the samples it covers to an empty list
// over this surface.
[[fragment]] TileHeader fsTileOpaque(TileVaryings in [[stage_in]], bool front [[front_facing]], SceneParams_default_0 constant* gScene [[buffer(0)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene;
    uint2 w;
    if (tileLights == 0) w = tileOpaqueL0_0(in.world, in.nrm, in.draw, front, &kc);
    else if (tileLights == 1) w = tileOpaqueL1_0(in.world, in.nrm, in.draw, front, &kc);
    else if (tileLights == 2) w = tileOpaqueL2_0(in.world, in.nrm, in.draw, front, &kc);
    else w = tileOpaque_0(in.world, in.nrm, in.draw, front, &kc);
    TileHeader o; o.h = uint4(w.x, w.y, 0u, 0u);
    return o;
}

// A translucent fragment's sample (depth zs; key, colour rg, ba; of `draw`) into the tile: the
// sample's depth goes out as the fragment's depth for the test against the opaque surface, and a
// sample that fails it keeps its tile contents.
static inline TileOut tileAppend(TileIn fb, float zs, uint draw, uint3 t, device atomic_uint* stripes, device uint* nodes, float2 pos,
                                 KernelContext_0 thread* kc) {
    TileOut o;
    o.h = fb.h;
    o.s0 = fb.s0;
    const uint od = fb.h.y >> 16;
    const bool earlier = od != 0u && draw + 1u < od;  // an opaque draw later than this one owns the tie
    if (earlier && zs == 0.0f) { o.depth = 0.0f; return o; }  // nothing is behind the far plane: unchanged
    o.depth = earlier ? as_type<float>(as_type<uint>(zs) - 1u) : zs;
    const uint4 w = uint4(as_type<uint>(zs), t.x, t.y, t.z);
    const uint n = fb.h.z;
    uint head = fb.h.w;
    if (n == 0u) o.s0 = w;
    else head = tilePush(w, head, stripes, nodes, tileSize_0(kc).z, pos);
    o.h = uint4(fb.h.x, fb.h.y, n + 1u, head);
    return o;
}

// Translucent geometry. Shading and the depth plane run once per pixel, the append per sample: only
// what is inlined into the function runs at pixel rate (header).
[[fragment]] __attribute__((flatten)) TileOut fsTileBuild(TileVaryings in [[stage_in]], bool front [[front_facing]], uint sid [[sample_id]], float4 pos [[position]], TileIn fb,
                                 SceneParams_default_0 constant* gScene [[buffer(0)]], device atomic_uint* stripes [[buffer(2)]], device uint* nodes [[buffer(3)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene;
    const float nz = tileNdcZ_0(in.clip);
    const float2 slope = float2(dfdx(nz), dfdy(nz));  // here, not in a callee (tier1_tile.slang, tileCentreDepth)
    const float zc = tileCentreDepth_0(in.clip, slope, int2(pos.xy), &kc);
    uint3 t;
    if (tileLights == 0) t = tileTranslucentL0_0(pos, in.clip, in.world, in.nrm, in.draw, front, &kc);
    else if (tileLights == 1) t = tileTranslucentL1_0(pos, in.clip, in.world, in.nrm, in.draw, front, &kc);
    else if (tileLights == 2) t = tileTranslucentL2_0(pos, in.clip, in.world, in.nrm, in.draw, front, &kc);
    else t = tileTranslucent_0(pos, in.clip, in.world, in.nrm, in.draw, front, &kc);
    return tileAppend(fb, tileSampleDepth_0(zc, slope, sid), in.draw, t, stripes, nodes, pos.xy, &kc);
}

// vsTileCard's outputs (tier1_tile.slang), matched by their user() names.
struct TileCardVaryings {
    float3 world [[user(WORLDPOS)]];
    uint glyph [[user(GLYPHIDX), flat]];
    uint anchor [[user(CARDANCHOR), flat]];
    float4 xa [[user(CARDXA), flat]];
    float4 xb [[user(CARDXB), flat]];
    float4 ya [[user(CARDYA), flat]];
    float4 yb [[user(CARDYB), flat]];
    float4 wa [[user(CARDWA), flat]];
    float4 wb [[user(CARDWB), flat]];
    float4 cxy [[user(CARDCXY), flat]];
    float2 cw [[user(CARDCW), flat]];
    float4 planeA [[user(PLANEA), flat]];
    float4 planeB [[user(PLANEB), flat]];
    float4 planeC [[user(PLANEC), flat]];
};

// A card's glyph (tier1_card.slang): the coverage of the pixel's footprint, from the glyph's pixel map at the
// pixel's centre, and the depth of the card's plane (tier1_card.slang's cardDepth), the same bits for every layer of the card.
// A fragment that adds no layer (tier1_card.slang's cardLayerKept) leaves the sample as it was, as in
// tier1_card_build.slang.
[[fragment]] __attribute__((flatten)) TileOut fsTileCard(TileCardVaryings in [[stage_in]], bool front [[front_facing]], uint sid [[sample_id]], float4 pos [[position]], TileIn fb,
                                SceneParams_default_0 constant* gScene [[buffer(0)]], CardParams_default_0 constant* gCard [[buffer(1)]],
                                device atomic_uint* stripes [[buffer(2)]], device uint* nodes [[buffer(3)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene; kc.gCard_0 = gCard;
    const float3 z = tileCardDepth_0(in.planeA, in.planeB, in.planeC, in.anchor, int2(pos.xy));
    const uint4 t = tileCard_0(in.glyph, int2(pos.xy), in.xa, in.xb, in.ya, in.yb, in.wa, in.wb, in.cxy, in.cw, in.anchor, in.world, front, &kc);
    const float zs = tileSampleDepth_0(z.x, z.yz, sid);
    if (t.w == 0u) { TileOut o; o.h = fb.h; o.s0 = fb.s0; o.depth = zs; return o; }  // no layer: unchanged
    return tileAppend(fb, zs, t.x >> 16, t.xyz, stripes, nodes, pos.xy, &kc);
}

// Each reachable overflow node belongs to just this sample. The tile kernel runs after its
// fragments and is the last reader, so it can splice sorted runs by changing only their links.
static uint tileMergeRuns(uint a, uint b, device uint* nodes) {
    if (a == 0u) return b;
    if (b == 0u) return a;
    TileFrag fa = tileNode(nodes, a), fb = tileNode(nodes, b);
    uint first = 0u, tail = 0u;
    for (uint i = 0u; i < TILE_MAX_WALK; ++i) {
        const bool takeA = tileInFront(fa, fb);
        const uint cur = takeA ? a : b;
        if (tail != 0u) nodes[tail * TILE_NODE_WORDS] = cur;
        else first = cur;
        tail = cur;
        const uint next = nodes[cur * TILE_NODE_WORDS];
        if (next == 0u) {
            nodes[cur * TILE_NODE_WORDS] = takeA ? b : a;
            break;
        }
        if (takeA) { a = next; fa = tileNode(nodes, a); }
        else { b = next; fb = tileNode(nodes, b); }
    }
    return first;
}

struct TileLink { float z; uint key; uint node; };
static inline bool tileLinkInFront(TileLink a, TileLink b, const device uint* nodes) {
    if (a.z != b.z) return a.z > b.z;
    if (a.key != b.key) return a.key > b.key;
    return tileInFront(tileNode(nodes, a.node), tileNode(nodes, b.node));
}

// Leave the slot and the last TILE_LOCAL-1 nodes for the ordinary local sort. Form runs of
// TILE_LOCAL from the excess, merging equal-size runs like carries in a binary counter. A refused
// allocation counts in n but has no node: stop at null even if the requested prefix is longer.
static uint tileSortedPrefix(uint extra, thread uint& head, device uint* nodes) {
#if TILE_MAX_WALK > 256 * TILE_LOCAL
#error Increase the number of run heads
#endif
    uint runs[8];  // at most 255 runs after reserving the local suffix
    uint count = 0u;
    while (extra != 0u && head != 0u) {
        TileLink order[TILE_LOCAL];
        int m = 0;
        while (m < TILE_LOCAL && extra != 0u && head != 0u) {
            const TileFrag f = tileNode(nodes, head);
            const TileLink link = {f.z, f.key, head};
            int j = m;
            while (j > 0 && tileLinkInFront(link, order[j - 1], nodes)) { order[j] = order[j - 1]; --j; }
            order[j] = link;
            ++m;
            --extra;
            head = nodes[head * TILE_NODE_WORDS];
        }
        // Drop duplicates as soon as the winning colour is known. Otherwise even thousands
        // of identical triangles traverse every merge level and the final compositor.
        uint tail = order[0].node;
        for (int k = 1; k < m; ++k) {
            if (order[k].z == order[k - 1].z && order[k].key == order[k - 1].key) continue;
            nodes[tail * TILE_NODE_WORDS] = order[k].node;
            tail = order[k].node;
        }
        nodes[tail * TILE_NODE_WORDS] = 0u;
        uint run = order[0].node;
        uint level = 0u;
        for (uint bits = count; (bits & 1u) != 0u; bits >>= 1u) {
            run = tileMergeRuns(runs[level], run, nodes);
            ++level;
        }
        runs[level] = run;
        ++count;
    }
    uint sorted = 0u;
    for (uint level = 0u; count != 0u; ++level, count >>= 1u)
        if ((count & 1u) != 0u) sorted = tileMergeRuns(runs[level], sorted, nodes);
    return sorted;
}

// One sample's list, sorted front to back by tileInFront, coinciding fragments of one key once,
// composited under one another (tier1_resolve.slang's compositeList's order). Returns the layers composited.
static uint tileComposite(uint4 slot, uint n, uint head, device uint* nodes, thread float4& ow, thread float4& st, thread uint& front,
                          KernelContext_0 thread* kc) {
    if (n == 0u) return 0u;
    uint layers = 0u;
    uint prefix = 0u;
    if (n > uint(TILE_LOCAL)) prefix = tileSortedPrefix(n - uint(TILE_LOCAL), head, nodes);
    TileFrag local[TILE_LOCAL];
    int m = 0;
    TileFrag f = tileSlot(slot);
    local[m++] = f;
    for (uint cur = head; cur != 0u && m < TILE_LOCAL; cur = nodes[cur * TILE_NODE_WORDS]) {
        f = tileNode(nodes, cur);
        int j = m;
        while (j > 0 && tileInFront(f, local[j - 1])) { local[j] = local[j - 1]; --j; }
        local[j] = f;
        ++m;
    }
    // Merge directly into the compositor. Equal depth and key can straddle the two runs;
    // comparing colour first ensures that the larger colour wins exactly once.
    if (prefix != 0u) {
        TileFrag next = tileNode(nodes, prefix);
        TileFrag last = next;
        int k = 0;
        for (uint i = 0u; i < n && (k < m || prefix != 0u); ++i) {
            if (k < m && (prefix == 0u || tileInFront(local[k], next))) f = local[k++];
            else {
                f = next;
                prefix = nodes[prefix * TILE_NODE_WORDS];
                if (prefix != 0u) next = tileNode(nodes, prefix);
            }
            if (layers != 0u && tileSameKey(f, last)) continue;
            tileUnder_0(f.key, f.rg, f.ba, &ow, &st, &front, kc);
            ++layers;
            last = f;
        }
        return layers;
    }
    for (int k = 0; k < m; ++k) {
        if (k > 0 && tileSameKey(local[k], local[k - 1])) continue;
        tileUnder_0(local[k].key, local[k].rg, local[k].ba, &ow, &st, &front, kc);
        ++layers;
    }
    return layers;
}

// The tile kernel: one thread per pixel after every fragment of the tile. Per sample the exact
// resolve of its list over the opaque surface or the background; over the four samples Y10.
kernel void tkTileResolve(imageblock<TileBlk, imageblock_layout_implicit> blk, ushort2 lid [[thread_position_in_threadgroup]],
                          ushort2 gid [[thread_position_in_grid]], SceneParams_default_0 constant* gScene [[buffer(0)]],
                          device uint* nodes [[buffer(3)]], device atomic_uint* counters [[buffer(4)]], device uint* store [[buffer(5)]],
                          const device uint* entities [[buffer(6)]],
                          texture2d<float, access::write> outOW [[texture(0)]], texture2d<float, access::write> outS [[texture(1)]],
                          texture2d<uint, access::write> outEdge [[texture(2)]], texture2d<uint, access::write> outEntity [[texture(3)]]) {
    thread KernelContext_0 kc; kc.gScene_0 = gScene;
    const uint4 size = tileSize_0(&kc), band = tileBand_0(&kc);
    if (uint(gid.x) >= size.x || uint(gid.y) < band.x || uint(gid.y) >= band.z) return;
    uint4 w[4];
    uint front0 = TILE_NO_DRAW, most = 0u;
    bool cut = false;
    for (ushort s = 0; s < 4; ++s) {
        const TileBlk f = blk.read(lid, s, imageblock_data_rate::sample);
        thread float4 ow = float4(0.0f), st = float4(0.0f, 0.0f, 0.0f, 1.0f);
        thread uint front = TILE_NO_DRAW;
        if (f.h.z > TILE_MAX_WALK) cut = true;
        else most = max(most, tileComposite(f.s0, f.h.z, f.h.w, nodes, ow, st, front, &kc));
        w[s] = tileEndStack_0(f.h.x, f.h.y, &ow, &st, &front, &kc);
        if (s == 0) front0 = front;
    }
    thread float3 sm;
    thread uint differ;
    const float4 ow = tileCombine_0(w[0], w[1], w[2], w[3], &sm, &differ);
    uint edge = 0u;
    if (differ != 0u) {
        const uint idx = atomic_fetch_add_explicit(counters, 1u, memory_order_relaxed);
        if (idx < size.w) {
            for (uint s = 0u; s < 4u; ++s) {
                device uint* e = store + (idx * 4u + s) * 4u;
                e[0] = w[s].x; e[1] = w[s].y; e[2] = w[s].z; e[3] = w[s].w;
            }
            edge = idx + 1u;
        }
    }
    if (most > 0u) atomic_fetch_max_explicit(counters + 1, most, memory_order_relaxed);
    if (cut) atomic_fetch_max_explicit(counters + 2, 1u, memory_order_relaxed);
    const uint2 p = uint2(gid);
    outOW.write(ow, p);
    outS.write(float4(sm, 0.0f), p);
    outEdge.write(uint4(edge), p);
    outEntity.write(uint4(front0 != TILE_NO_DRAW ? entities[tileEntitySlot_0(front0, &kc)] : 0u), p);
}
)msl";

// The two list attachments (header, slot): four words a sample each.
const MTLPixelFormat kListFormats[2] = {MTLPixelFormatRGBA32Uint, MTLPixelFormatRGBA32Uint};

MTL4LibraryFunctionDescriptor* function(id<MTLLibrary> lib, const char* name) {
  MTL4LibraryFunctionDescriptor* f = [MTL4LibraryFunctionDescriptor new];
  f.library = lib;
  f.name = [NSString stringWithUTF8String:name];
  return f;
}

class MtlTilePass final : public TilePass {
 public:
  MtlTilePass(Device& d, uint32_t w, uint32_t h, bool original) : dev_(d), width_(w), height_(h) {
    id<MTLDevice> device = metal::device(d);
    id<MTL4Compiler> compiler = metal::compiler(d);
    if (!device.areRasterOrderGroupsSupported) throw std::runtime_error("Tier1Pass: the tile variant needs raster order groups");
    const ShaderSource& src = shaders::tier1_tile();
    const std::string text = std::string(src.msl) + (original?kMslOriginal:kMsl);
    NSError* err = nil;
    MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
    ld.source = [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
    MTLCompileOptions* co = [MTLCompileOptions new];
    co.mathMode = MTLMathModeSafe;  // as the backend compiles every module (device_mtl.mm)
    co.preserveInvariance = YES;
    ld.options = co;
    ld.name = @"tier1.tile";
    id<MTLLibrary> lib = [compiler newLibraryWithDescriptor:ld error:&err];
    if (!lib) fail("the tile pass's MSL does not compile", err);

    lib_ = lib;
    compiler_ = compiler;
    MTL4TileRenderPipelineDescriptor* td = [MTL4TileRenderPipelineDescriptor new];
    td.label = @"tier1.tile.resolve";
    td.tileFunctionDescriptor = function(lib, "tkTileResolve");
    td.rasterSampleCount = 4;
    td.threadgroupSizeMatchesTileSize = YES;
    for (int i = 0; i < 2; ++i) td.colorAttachments[i].pixelFormat = kListFormats[i];
    kernel_ = [compiler newRenderPipelineStateWithDescriptor:td compilerTaskOptions:nil error:&err];
    if (!kernel_) fail("the tile kernel's pipeline", err);
    tile_w_ = kernel_.maxTotalThreadsPerThreadgroup >= 512 ? 32 : 16;

    MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
    dd.depthCompareFunction = MTLCompareFunctionGreaterEqual;  // reversed Z; at equal depth the later opaque draw
    dd.depthWriteEnabled = YES;
    ds_opaque_ = [device newDepthStencilStateWithDescriptor:dd];
    dd.depthWriteEnabled = NO;
    ds_build_ = [device newDepthStencilStateWithDescriptor:dd];

    MTL4ArgumentTableDescriptor* ad = [MTL4ArgumentTableDescriptor new];
    ad.maxBufferBindCount = metal::vertexBufferSlot(0) + 1;
    ad.maxTextureBindCount = 4;
    table_ = [device newArgumentTableWithDescriptor:ad error:&err];
    if (!table_) fail("argument table", err);

    MTLTextureDescriptor* md = [MTLTextureDescriptor new];
    md.textureType = MTLTextureType2DMultisample;
    md.width = w;
    md.height = h;
    md.sampleCount = 4;
    md.usage = MTLTextureUsageRenderTarget;
    md.storageMode = MTLStorageModeMemoryless;  // no allocation: nothing to make resident
    for (int i = 0; i < 2; ++i) {
      md.pixelFormat = kListFormats[i];
      if (!(lists_[i] = [device newTextureWithDescriptor:md])) fail("memoryless attachment", nil);
    }
    md.pixelFormat = MTLPixelFormatDepth32Float;
    if (!(depth_ = [device newTextureWithDescriptor:md])) fail("memoryless depth", nil);
  }

  // A render pipeline of the tile pass; `lights` is the function constant tileLights (fsTileOpaque and
  // fsTileBuild read it; -1, the loop over the step's count, for the others).
  id<MTLRenderPipelineState> render(const char* vs, const char* fs, uint32_t writes, int lights) {
    MTL4RenderPipelineDescriptor* pd = [MTL4RenderPipelineDescriptor new];
    pd.label = [NSString stringWithUTF8String:fs];
    pd.vertexFunctionDescriptor = function(lib_, vs);
    MTL4SpecializedFunctionDescriptor* sd = [MTL4SpecializedFunctionDescriptor new];
    sd.functionDescriptor = function(lib_, fs);
    MTLFunctionConstantValues* cv = [MTLFunctionConstantValues new];
    [cv setConstantValue:&lights type:MTLDataTypeInt atIndex:0];
    sd.constantValues = cv;
    pd.fragmentFunctionDescriptor = sd;
    pd.rasterSampleCount = 4;
    pd.inputPrimitiveTopology = MTLPrimitiveTopologyClassTriangle;
    const NSUInteger slot = metal::vertexBufferSlot(0);
    MTLVertexDescriptor* vd = [MTLVertexDescriptor new];  // position, normal: the RHI's Float3 x 2, stride 24
    vd.layouts[slot].stride = 24;
    vd.layouts[slot].stepFunction = MTLVertexStepFunctionPerVertex;
    vd.layouts[slot].stepRate = 1;
    for (NSUInteger a = 0; a < 2; ++a) {
      vd.attributes[a].format = MTLVertexFormatFloat3;
      vd.attributes[a].offset = 12 * a;
      vd.attributes[a].bufferIndex = slot;
    }
    if (std::string(vs) == "vsMesh") pd.vertexDescriptor = vd;  // vsCard pulls its glyph records
    for (int i = 0; i < 2; ++i) {
      pd.colorAttachments[i].pixelFormat = kListFormats[i];
      pd.colorAttachments[i].writeMask = ((writes >> i) & 1u) ? MTLColorWriteMaskAll : MTLColorWriteMaskNone;
    }
    NSError* e = nil;
    id<MTLRenderPipelineState> p = [compiler_ newRenderPipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&e];
    if (!p) fail((std::string("render pipeline ") + fs).c_str(), e);
    return p;
  }

  // The card pipeline (cards shade through the loop, tier1_tile.slang): made by make_cards, never by a
  // pass that has seen no card (Tier1Pass::make_card_pipelines says why).
  bool make_cards() override {
    if (card_) return false;
    card_ = render("vsTileCard", "fsTileCard", 0b11u, -1);
    return true;
  }

  // The opaque and build pipelines of a light form, made on its first use (in record). A creation
  // that throws leaves the form unmade, and the next use makes only what is missing.
  void ensure_light_form(uint32_t form) {
    if (opaque_[form] && build_[form]) return;
    const int lights = form == kLightsDynamicForm ? -1 : int(form);
    if (!opaque_[form]) opaque_[form] = render("vsMesh", "fsTileOpaque", 0b01u, lights);
    if (!build_[form]) build_[form] = render("vsMesh", "fsTileBuild", 0b11u, lights);
  }

  ~MtlTilePass() override {
    for (id o : {(id)card_, (id)kernel_, (id)ds_opaque_, (id)ds_build_, (id)table_, (id)lists_[0], (id)lists_[1], (id)depth_})
      if (o) metal::releaseLater(dev_, nil, o);
    for (uint32_t f = 0; f < kLightForms; ++f)
      for (id o : {(id)opaque_[f], (id)build_[f]})
        if (o) metal::releaseLater(dev_, nil, o);
  }

  void record(CommandEncoder& enc, const Prepared& p, uint32_t step, const TileBindings& b) override {
    ensure_light_form(b.light_form);
    std::vector<NativeUse> uses = {
        {nullptr, b.uniforms, Access::Read, kNativeVertex | kNativeFragment | kNativeTile},
        {nullptr, b.draws, Access::Read, kNativeVertex | kNativeFragment | kNativeTile},
        {nullptr, b.entities, Access::Read, kNativeTile},
        {nullptr, b.glyphs, Access::Read, kNativeVertex | kNativeFragment | kNativeTile},
        {nullptr, b.curves, Access::Read, kNativeFragment | kNativeTile},
        {nullptr, b.words, Access::Read, kNativeFragment | kNativeTile},
        {nullptr, b.stripes, Access::Write, kNativeFragment},
        {nullptr, b.nodes, Access::Write, kNativeFragment | kNativeTile},
        {nullptr, b.counters, Access::Write, kNativeTile},
        {nullptr, b.store, Access::Write, kNativeTile},
        {b.y10->ow, nullptr, Access::Write, kNativeTile},
        {b.y10->s, nullptr, Access::Write, kNativeTile},
        {b.y10->edge, nullptr, Access::Write, kNativeTile},
        {b.y10->entity, nullptr, Access::Write, kNativeTile},
        {b.depth, nullptr, Access::Write, kNativeDepthAttachment},
    };
    // Each buffer once: a mesh's index buffer unless it is its vertex buffer; the pre-pass's streams
    // (after the meshes', Prepared::mesh_buffers) hold both.
    for (Buffer* v : p.vertex_buffers) uses.push_back({nullptr, v, Access::Read, kNativeVertexInput});
    for (size_t j = 0; j < p.mesh_buffers; ++j)
      if (p.index_buffers[j] != p.vertex_buffers[j]) uses.push_back({nullptr, p.index_buffers[j], Access::Read, kNativeVertexInput});
    NativePass* np = enc.beginNativePass({uses, "tier1.tile"});
    if (!np) throw std::runtime_error("Tier1Pass: the tile pass was refused");
    @autoreleasepool {  // the pass's own Metal calls (native.h)
      MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
      pd.tileWidth = tile_w_;  // stated: the tile kernel is dispatched with this size
      pd.tileHeight = kTileHeight;
      pd.renderTargetWidth = width_;
      pd.renderTargetHeight = height_;
      for (int i = 0; i < 2; ++i) {
        MTLRenderPassColorAttachmentDescriptor* a = pd.colorAttachments[i];
        a.texture = lists_[i];
        a.storeAction = MTLStoreActionDontCare;
        // The header starts as an empty list over the background; a slot is read only below the
        // sample's fragment count.
        a.loadAction = i == 0 ? MTLLoadActionClear : MTLLoadActionDontCare;
        a.clearColor = MTLClearColorMake(0, 0, 0, 0);
      }
      MTLRenderPassDepthAttachmentDescriptor* da = pd.depthAttachment;
      da.texture = depth_;
      da.loadAction = MTLLoadActionClear;
      da.clearDepth = 0.0;
      da.storeAction = MTLStoreActionMultisampleResolve;  // sample 0 into Y10's depth, as abuf_px_cs reads it
      da.resolveTexture = metal::texture(b.depth);
      da.depthResolveFilter = MTLMultisampleDepthResolveFilterSample0;

      id<MTL4RenderCommandEncoder> re = [metal::commandBuffer(np) renderCommandEncoderWithDescriptor:pd];
      if (!re) {
        np->end();
        metal::reportError(dev_, "Tier1Pass (tile): Metal refused the tile pass's render encoder");
        throw std::runtime_error("Tier1Pass: the tile pass's render encoder was refused");
      }
      re.label = @"tier1.tile";
      metal::beginEncoder(np, re);
      [table_ setAddress:metal::bindGroupAddress(b.scene) atIndex:kBufScene];
      [table_ setAddress:metal::bindGroupAddress(b.card) atIndex:kBufCard];
      [table_ setAddress:metal::buffer(b.stripes).gpuAddress atIndex:kBufStripes];
      [table_ setAddress:metal::buffer(b.nodes).gpuAddress atIndex:kBufNodes];
      [table_ setAddress:metal::buffer(b.counters).gpuAddress atIndex:kBufCounters];
      [table_ setAddress:metal::buffer(b.store).gpuAddress atIndex:kBufStore];
      [table_ setAddress:metal::buffer(b.entities).gpuAddress atIndex:kBufEntities];
      [table_ setTexture:metal::texture(b.y10->ow).gpuResourceID atIndex:kTexOW];
      [table_ setTexture:metal::texture(b.y10->s).gpuResourceID atIndex:kTexS];
      [table_ setTexture:metal::texture(b.y10->edge).gpuResourceID atIndex:kTexEdge];
      [table_ setTexture:metal::texture(b.y10->entity).gpuResourceID atIndex:kTexEntity];
      [re setArgumentTable:table_ atStages:MTLRenderStageVertex | MTLRenderStageFragment | MTLRenderStageTile];
      [re setFrontFacingWinding:MTLWindingCounterClockwise];
      [re setScissorRect:(MTLScissorRect){0, b.y0, width_, b.y1 - b.y0}];
      [re setRenderPipelineState:opaque_[b.light_form]];
      [re setDepthStencilState:ds_opaque_];
      draw(re, p, step, p.opaque);
      [re setRenderPipelineState:build_[b.light_form]];
      [re setDepthStencilState:ds_build_];
      draw(re, p, step, p.translucent);
      if (!p.cards.empty()) {
        [re setRenderPipelineState:card_];
        [re setCullMode:MTLCullModeNone];
        for (const Prepared::Card& c : p.cards)
          [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:NSUInteger(c.first_glyph) * 6 vertexCount:NSUInteger(c.glyphs) * 6];
      }
      [re setRenderPipelineState:kernel_];
      [re dispatchThreadsPerTile:MTLSizeMake(tile_w_, kTileHeight, 1)];
      [re endEncoding];
    }
    np->end();
  }

 private:
  [[noreturn]] void fail(const char* what, NSError* err) {
    throw std::runtime_error(std::string("Tier1Pass (tile): ") + what + (err ? std::string(": ") + err.localizedDescription.UTF8String : ""));
  }

  // The draws of `list` at `step`, as detail::draw_list draws them through the interface: the cull
  // mode of the draw's winding, one instance with the draw's index as its first.
  void draw(id<MTL4RenderCommandEncoder> re, const Prepared& p, uint32_t step, const std::vector<uint32_t>& list) {
    for (uint32_t i : list) {
      const DrawGeometry& g = p.geom(step, i);
      if (!g.index_count) continue;
      const CullMode c = p.cull_of(step, i);
      [re setCullMode:c == CullMode::None ? MTLCullModeNone : c == CullMode::Front ? MTLCullModeFront : MTLCullModeBack];
      [table_ setAddress:metal::buffer(g.vertices).gpuAddress + g.vertex_offset atIndex:metal::vertexBufferSlot(0)];
      id<MTLBuffer> ib = metal::buffer(g.indices);
      [re drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                     indexCount:g.index_count
                      indexType:MTLIndexTypeUInt32
                    indexBuffer:ib.gpuAddress + g.index_offset
              indexBufferLength:ib.length - g.index_offset
                  instanceCount:1
                     baseVertex:0
                   baseInstance:i];
    }
  }

  static constexpr NSUInteger kTileHeight = 16;
  Device& dev_;
  uint32_t width_, height_;
  NSUInteger tile_w_ = 16;
  id<MTLLibrary> lib_;
  id<MTL4Compiler> compiler_;
  id<MTLRenderPipelineState> opaque_[kLightForms] = {}, build_[kLightForms] = {};  // by light form, made on first use
  id<MTLRenderPipelineState> card_, kernel_;
  id<MTLDepthStencilState> ds_opaque_, ds_build_;
  id<MTL4ArgumentTable> table_;
  id<MTLTexture> lists_[2];
  id<MTLTexture> depth_;
};

}  // namespace

std::unique_ptr<TilePass> make_tile_pass(Device& d, uint32_t width, uint32_t height, bool original) {
  if (d.caps().backend != Backend::Metal || !d.caps().tileMemory) return nullptr;
  @autoreleasepool {  // the variant's own Metal calls (native.h)
    return std::make_unique<MtlTilePass>(d, width, height, original);
  }
}

}  // namespace palladion::render::tier1::detail
