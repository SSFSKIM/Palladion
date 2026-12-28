// The Metal tile variant of Tier 1's transparency (`tile`, S3's `tiler`; tier1.h states the path),
// as far as Slang can say it. Slang has no framebuffer fetch, raster order groups, imageblocks or
// tile kernels, so that pass's entry points are hand-written MSL in cpp/render/tier1/src/tile_mtl.mm,
// appended to this module's Metal output: they hold storage and plumbing only, and everything a
// fragment or a sample computes comes from the functions below, which are the shared path's own
// (tier1_geometry.slang, tier1_list.slang), so the two variants' Y10 have one source.
//
// The MSL calls these by their emitted names (`<name>_0`, a trailing KernelContext_0 pointer when
// they read gScene or gCard; the MSL binds gScene at buffer 0 and gCard, tier1_card.slang's, at 1).
// Hence: every export takes and returns scalars and vectors only (Slang passes a struct by pointer
// and renames its fields) and has a name unique in the module; one called from the tile kernel takes
// no derivative.
//
// Inlining, by stage:
//  * A fragment function that reads its sample (framebuffer fetch, sample_id) runs per sample on
//    Apple GPUs, which run its sample-independent part once per pixel only where that part lies in
//    the function's own body: behind a call that is not inlined, shading runs once per covered sample
//    (K6.c: the tile pass took about 1.5 times as long on W-3d). So nothing a per-sample fragment
//    computes may be left as a call. Two mechanisms hold that, one per compiler:
//      - Slang: every function the fragment stage's exports reach is [ForceInline] where it is
//        defined (tier1_geometry, tier1_card, tier1_list, half16), or restated in the export
//        (tileCentreDepth's depth plane), so each export Slang emits is a leaf;
//      - Metal: fsTileBuild and fsTileCard (tile_mtl.mm) are `flatten`, which inlines those leaves.
//        `flatten` alone is not enough: it does not reach a callee's callees.
//    cpp/render/tier1/tests/tile_pixel_rate.py checks both: each export a per-sample fragment calls
//    is a leaf in the emitted MSL, and, where the Metal toolchain is installed, the fragment's AIR
//    calls no function of the module. A new callee on the fragment path is [ForceInline].
//  * The tile stage's exports are left to the Metal compiler to inline. They were [noinline], which
//    slangc 2026.17 ignored and 2026.23 honours: a real call per composited fragment and per sample,
//    passing the stack by thread pointer, cost the tile pass about 11 ms at 8 steps on W-3d (K6.d's E2,
//    K6.f's reading of the two compilers' MSL).
#include "tier1_geometry.slang"
#include "tier1_list.slang"
#include "tier1_card.slang"

// ---- fragment stage ---------------------------------------------------------------------------

// The depth plane of a fragment at pixel p's centre, as tier1_build.slang's buildNode evaluates it:
// msaa.slang's depthPlane and depthAt, their arithmetic restated so that no call is left in a
// fragment's body. The slopes come from the caller: the derivatives of tileNdcZ taken in the fragment
// function's own body, since on Apple GPUs a derivative taken inside a function the fragment calls is
// wrong on pixels a primitive covers in part when the fragment runs per sample (found at K6.b: the
// glow's diagonal in k6-partial-coverage).
float tileNdcZ(float4 clip) { return clip.z / clip.w; }

float tileCentreDepth(float4 clip, float2 slope, int2 p) {
    float3 ndc = clip.xyz / clip.w;
    float2 viewport = float2(gScene.step.size.xy);
    float3 at = float3((ndc.x * 0.5 + 0.5) * viewport.x, (0.5 - ndc.y * 0.5) * viewport.y, ndc.z);
    float2 pos = float2(p) + 0.5;
    return at.z + slope.x * (pos.x - at.x) + slope.y * (pos.y - at.y);  // depthAt's arithmetic, inline
}

// Called from the hand-written fsTileCard as a function of its own, it makes Metal's shader
// validation abort the process inside MetalTools (a nil inserted while decoding a report, K6.b
// report), though it touches no memory; inlined, by fsTileCard's flatten, it does not.
float tileSampleDepth(float centre, float2 slope, uint s) { return sampleDepthAt(centre, slope, s); }
export float tileTouching(float centre, float2 slope) { return touching(centre, slope); }

// A translucent fragment as the build stores it: (key, colour rg, colour ba), the colour
// premultiplied (display-linear, or pre-exposed radiance) as four halves. One export per light count
// (tier1_geometry.slang, kLightsSpecialised): tileTranslucent loops over the step's count,
// tileTranslucentL<n> is compiled for n lights; tile_mtl.mm's fragment picks one by a function
// constant, so each pipeline holds one.
[ForceInline]
uint3 translucent<let NL : int>(float4 pos, float4 clip, float3 world, float3 nrm, float value, uint draw, bool front) {
    VSOut i;
    i.pos = pos; i.clip = clip; i.world = world; i.nrm = nrm; i.value = value; i.draw = draw;
    float4 c = shade<NL>(i, front);
    return uint3(draw << 16, packHalf2(c.r, c.g), packHalf2(c.b, c.a));
}
#define T1_TILE_TRANSLUCENT(NAME, NL) \
    uint3 NAME(float4 pos, float4 clip, float3 world, float3 nrm, float value, uint draw, bool front) { \
        return translucent<NL>(pos, clip, world, nrm, value, draw, front); \
    }
T1_TILE_TRANSLUCENT(tileTranslucent, kLightsDynamic)
T1_TILE_TRANSLUCENT(tileTranslucentL0, 0)
T1_TILE_TRANSLUCENT(tileTranslucentL1, 1)
T1_TILE_TRANSLUCENT(tileTranslucentL2, 2)

// The tile variant's card vertex: vsCard's (tier1_card.slang's cardVertex, the glyph's pixel map with it),
// and the card's depth plane, read here once a vertex from the plane record the card names
// (tier1_card.slang's cardDepth reads the same record per fragment, which the list variant keeps) and
// passed flat, so that a tile card fragment reads no record for its depth: A1..A4, B1..B4, (hi, lo, the
// sample slopes), the anchor's bits (internal.h's card_depth_plane). The same bits as the list
// variant's: the same record's floats.
struct TileCardVSOut {
    float4 pos : SV_Position;
    float3 world : WORLDPOS;
    nointerpolation uint glyph : GLYPHIDX;
    nointerpolation uint anchor : CARDANCHOR;
    nointerpolation float4 xa : CARDXA;
    nointerpolation float4 xb : CARDXB;
    nointerpolation float4 ya : CARDYA;
    nointerpolation float4 yb : CARDYB;
    nointerpolation float4 wa : CARDWA;
    nointerpolation float4 wb : CARDWB;
    nointerpolation float4 cxy : CARDCXY;
    nointerpolation float2 cw : CARDCW;
    nointerpolation float4 planeA : PLANEA;
    nointerpolation float4 planeB : PLANEB;
    nointerpolation float4 planeC : PLANEC;
};

[shader("vertex")]
TileCardVSOut vsTileCard(uint vid : SV_VulkanVertexID) {
    CardVSOut c = cardVertex(vid);
    TileCardVSOut o;
    o.pos = c.pos;
    o.world = c.world;
    o.glyph = c.glyph;
    o.anchor = c.anchor;
    o.xa = c.xa; o.xb = c.xb; o.ya = c.ya; o.yb = c.yb; o.wa = c.wa; o.wb = c.wb; o.cxy = c.cxy; o.cw = c.cw;
    DrawRec pl = gScene.draws[cardOf(gCard.glyphs[c.glyph].meta.x).look.meta.w];
    o.planeA = pl.mvp[0];
    o.planeB = pl.mvp[1];
    o.planeC = float4(pl.mvp[2].x, pl.mvp[2].y, pl.mvp[3].x, pl.mvp[3].y);
    return o;
}

// The depth of a card glyph's card at pixel p's centre and its slopes (z, A, B), from the plane
// vsTileCard passes, which tileSampleDepth takes to the fragment's sample.
float3 tileCardDepth(float4 a, float4 b, float4 c, uint anchor, int2 p) {
    return cardPlaneDepth(a, b, float4(c.x, c.y, asfloat(anchor), 0.0), float4(c.z, c.w, 0.0, 0.0), p);
}

// A card fragment as the build stores it: (key, colour rg, colour ba), and 1 when it adds a layer
// (tier1_card.slang's cardLayerKept); its colour tier1_card.slang's cardColour at pixel p's centre, the
// glyph's pixel map (its rows, then the card's anchor) from vsTileCard.
uint4 tileCard(uint gi, int2 p, float4 xa, float4 xb, float4 ya, float4 yb, float4 wa, float4 wb, float4 cxy, float2 cw, uint anchor,
               float3 world, bool front) {
    CardMap m = cardMapIn(xa, xb, ya, yb, wa, wb, cxy, cw);
    float4 c = cardColour<kLightsDynamic>(gi, p, m, anchor, world, front);  // cards are few pixels: one form
    uint4 meta = gCard.glyphs[gi].meta;
    return uint4((meta.x << 16) | meta.y, packHalf2(c.r, c.g), packHalf2(c.b, c.a), cardLayerKept(c) ? 1u : 0u);
}

// An opaque fragment as the tile header keeps it: its colour as the opaque pass's target would hold
// it (tier1_opaque.slang's fsOpaque) in three halves, and its draw + 1: (r | g << 16, b | (draw + 1) << 16).
// Per light count, as tileTranslucent.
[ForceInline]
uint2 opaqueHeader<let NL : int>(float3 world, float3 nrm, float value, uint draw, bool front) {
    Look d = lookOf(draw);
    d.base.rgb = surfaceColour(d, value);
    holdMaterial(d);
    float3 c = (d.meta.x & kFlagDisplay) != 0 ? d.base.rgb : sceneRadiance<NL>(d, world, nrm, front);
    return uint2(packHalf2(c.r, c.g), f2h(c.b) | ((draw + 1u) << 16));
}
#define T1_TILE_OPAQUE(NAME, NL) \
    uint2 NAME(float3 world, float3 nrm, float value, uint draw, bool front) { return opaqueHeader<NL>(world, nrm, value, draw, front); }
T1_TILE_OPAQUE(tileOpaque, kLightsDynamic)
T1_TILE_OPAQUE(tileOpaqueL0, 0)
T1_TILE_OPAQUE(tileOpaqueL1, 1)
T1_TILE_OPAQUE(tileOpaqueL2, 2)

// ---- tile stage -------------------------------------------------------------------------------

// The step's sizes (width, height, node capacity, store capacity) and its band (first row, lights,
// end row). tileSize is called by the fragment stage too (an overflow's node capacity).
uint4 tileSize() { return gScene.step.size; }
uint4 tileBand() { return gScene.step.band; }

// Composites one fragment under the sample's stack; the stack is (O, W) in `ow`, (S, T) in `st`.
void tileUnder(uint id, uint rg, uint ba, inout float4 ow, inout float4 st, inout uint front) {
    Acc a;
    a.O = ow.xyz; a.W = ow.w; a.S = st.xyz; a.T = st.w; a.front = front;
    Frag f;
    f.z = 0; f.id = id; f.rg = rg; f.ba = ba;
    under(a, f);
    ow = float4(a.O, a.W); st = float4(a.S, a.T); front = a.front;
}

// Ends the sample's stack with the header's opaque surface, or the background; the sample's words.
uint4 tileEndStack(uint hx, uint hy, inout float4 ow, inout float4 st, inout uint front) {
    Acc a;
    a.O = ow.xyz; a.W = ow.w; a.S = st.xyz; a.T = st.w; a.front = front;
    uint od = hy >> 16;
    float3 opaque = float3(unpackHalf2(hx), h2f(hy & 0xFFFFu));
    bool scene = od != 0u && !displayReferred(od - 1u);
    uint4 w = endStack(a, od, opaque, scene, gScene.step.background.rgb);
    ow = float4(a.O, a.W); st = float4(a.S, a.T); front = a.front;
    return w;
}

// The entity-table slot of a key (tier1_scene.slang).
uint tileEntitySlot(uint key) { return entitySlot(key); }

float4 tileCombine(uint4 w0, uint4 w1, uint4 w2, uint4 w3, out float3 s, out uint differ) {
    float4 ow;
    bool d;
    combineSamples(w0, w1, w2, w3, ow, s, d);
    differ = d ? 1u : 0u;
    return ow;
}

// Exists so that slangc emits the functions above; no pipeline is made from it.
[shader("fragment")]
float4 fsTileExports(VSOut i, bool front : SV_IsFrontFace, uint s : SV_SampleIndex) : SV_Target0 {
    float nz = tileNdcZ(i.clip);
    float2 slope = float2(ddx(nz), ddy(nz));
    float zc = tileCentreDepth(i.clip, slope, int2(i.pos.xy));
    uint3 t = tileTranslucent(i.pos, i.clip, i.world, i.nrm, i.value, i.draw, front) + tileTranslucentL0(i.pos, i.clip, i.world, i.nrm, i.value, i.draw, front) +
              tileTranslucentL1(i.pos, i.clip, i.world, i.nrm, i.value, i.draw, front) + tileTranslucentL2(i.pos, i.clip, i.world, i.nrm, i.value, i.draw, front);
    uint2 o = tileOpaque(i.world, i.nrm, i.value, i.draw, front) + tileOpaqueL0(i.world, i.nrm, i.value, i.draw, front) +
              tileOpaqueL1(i.world, i.nrm, i.value, i.draw, front) + tileOpaqueL2(i.world, i.nrm, i.value, i.draw, front);
    float z = tileSampleDepth(zc, slope, s);
    float4 ow = float4(0), st = float4(0, 0, 0, 1);
    uint fr = kNoDraw;
    tileUnder(t.x, t.y, t.z, ow, st, fr);
    uint4 w = tileEndStack(o.x, o.y, ow, st, fr);
    float3 sm;
    uint differ;
    float4 r = tileCombine(w, w, w, w, sm, differ);
    uint4 cd = tileCard(i.draw, int2(i.pos.xy), i.pos, i.pos, i.pos, i.pos, i.pos, i.pos, i.pos, i.world.xy, i.draw, i.world, front);
    float3 cz = tileCardDepth(i.world.xyzz, i.world.xyzz, i.world.xyzz, i.draw, int2(i.pos.xy));
    return r + float4(sm, z + cz.x + cz.y + cz.z) + float4(tileSize() + tileBand() + cd) + float(differ + fr + tileEntitySlot(fr));
}
