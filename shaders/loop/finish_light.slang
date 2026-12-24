// engine.finish.source3d (cpp/render/view3d/include/palladion/render/view3d/glow.h): the small picture that bloom and halation
// start from (palladion/glow_source.slang), of a frame with 3D. The composite's own picture ends at white, so this reads the view
// and the overlay that the composite reads, and gives the 3D light the look of a screen 100 times as bright (look_light.slang).
#include "palladion/look_light.slang"
#include "palladion/glow_source.slang"

struct LightParams {
    uint3* records;
    uint* sums;       // of what moves: GLOW_SUMS numbers a cell, of which a 65536th is one
    uint4* samples;
    uint4* overlay;
    uint4* overlayTiles;
    uint4* glassSamples;
    uint extent;      // x in the low half, y in the high one
    uint margin;      // of the view about the picture, px
    uint stored;      // records in the view's store; a larger edge names none
    uint glassStored;
    uint flags;       // HAS_OVERLAY, GLASS; from bit 8 on the look
    float level;
    float exposure;
    uint drawn;       // how many draws `away` has
    float4 depth;     // the raster's at a distance d: x + y / d, or x + y d where z is 0
    float2 past;      // the shutter's ends, from the view's instant on, of the part that the motion is of
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2D<float2>> glassNear;  // y 0 where nothing transparent is
    DescriptorHandle<Texture2D<float4>> glassOw;
    DescriptorHandle<Texture2D<float4>> glassS;
    DescriptorHandle<Texture2D<uint>> glassEdge;
    DescriptorHandle<Texture2D<float2>> motion;       // px: of what is solid, and of the transparent layer, which has the solid's where it has nothing
    DescriptorHandle<Texture2D<float2>> glassMotion;
    DescriptorHandle<Texture2D<uint2>> near;          // of the nearest solid surface: one over its distance, and its draw's number and one
    float4* away;     // of each draw, for a place of the view (px, its depth, 1): its distance after that part of the shutter, over that before
};
struct LightPush {
    uint64_t p;       // LightParams: Metal takes no pushed pointer to handles
    uint row0, rows;  // the chunk, in cells
};
[[vk::push_constant]] ConstantBuffer<LightPush> gPush;
#define gLight (*(LightParams*)gPush.p)
static const uint GLASS = 4u, GLASS_MOVES = 8u;

// What compose_step.slang asks of its kernel. Its own look and its background are not used here.
struct Unused { float* tables; uint flags; };
static const Unused g = { nullptr, 0u };
float3 ocioViewTransform(uint view, float3 x) { return x; }
#include "../regions/compose_step.slang"

// compose_step.slang's closeRun of one step, exposed, with the other look.
// `at`: the pixel of the view; `inFrame`: whether the frame has it, as `xy`.
float3 lightAt(uint2 at, uint2 xy, bool inFrame) {
    const uint width = gLight.extent & 0xffffu;
    const OverlayRec ov = unpackOverlay(inFrame && (gLight.flags & HAS_OVERLAY) != 0u ? overlayRecord(gLight.overlay, gLight.overlayTiles, xy, width) : uint4(0u));
    if (ov.a == 1.0) return srgbDecode(ov.o) * gLight.exposure;
    View view = { gLight.samples, gLight.stored, 1u, gLight.ow, gLight.s, gLight.edge };
    if ((gLight.flags & GLASS) != 0u && gLight.glassNear.Load(int3(at, 0)).y != 0.0)
        view = { gLight.glassSamples, gLight.glassStored, 1u, gLight.glassOw, gLight.glassS, gLight.glassEdge };
    float4 ow;
    float3 s;
    contribution(view, at, ov, ow, s);
    float3 B = ow.xyz;
    if (ow.w > 0.0) {
        const float3 light = s / ow.w * gLight.exposure;
        const float most = max(max(light.x, light.y), light.z) * LOOK_MOST;
        // What can't glow is most of a frame.
        if (most * ow.w + max(max(B.x, B.y), B.z) * gLight.exposure <= gLight.level && all(ov.o == 0.0)) return float3(0.0);
        B += ow.w * lookLight(gLight.flags >> 8, light) / gLight.exposure;
    }
    if (ov.a != 0.0 || any(ov.o != 0.0)) {
        const float3 below = srgbEncode(B), sum = ov.o + (1.0 - ov.a) * below;
        B = srgbDecode(any(ov.o > ov.a) ? min(sum, select(B > 1.0, max(below, 1.0), float3(1.0))) : sum);
    }
    return B * gLight.exposure;
}

uint cellsAcross() { return ((gLight.extent & 0xffffu) + 3u) / 4u; }

[shader("compute")]
[numthreads(16, 4, 1)]
void csGlowLight(uint3 t : SV_DispatchThreadID) {
    const uint2 extent = uint2(gLight.extent & 0xffffu, gLight.extent >> 16);
    const uint across = cellsAcross();
    if (t.x >= across || t.y >= gPush.rows) return;
    const uint2 cell = uint2(t.x, gPush.row0 + t.y);
    GlowCell sum = GlowCell();
    for (uint k = 0; k < 16u; ++k) {
        const uint2 at = uint2(k & 3u, k >> 2u), xy = cell * 4u + at;
        if (all(xy < extent)) sum.add(at, glowOf(lightAt(xy + gLight.margin, xy, true), gLight.level));
    }
    gLight.records[cell.y * across + cell.x] = sum.record();
}

// ---- The same of a frame that moves: the light of each cell of the view goes to every cell that it passes in the shutter, in
// equal parts, or a fast lamp's glow would stand at one place of the streak that the lamp draws. The cells begin in the view's
// margin: what comes into the frame meanwhile is there.

static const uint GLOW_SUMS = 10u;
static const float SUM_UNIT = 65536.0;

[shader("compute")]
[numthreads(64, 1, 1)]
void csGlowClear(uint3 t : SV_DispatchThreadID) {  // `row0` words a row, `rows` in all
    const uint i = t.y * gPush.row0 + t.x;
    if (i < gPush.rows) gLight.sums[i] = 0u;
}

void give(uint* to, float v) { if (v != 0.0) InterlockedAdd(*to, uint(int(floor(clamp(v, -4096.0, 4096.0) * SUM_UNIT + 0.5)))); }

// Whether what is seen at `to` after `f` of that part hides what is `near` there: its place is asked twice, the second time where
// what is seen there now came from. So what moves along with a lamp, its shade or its stand, hides none of its way.
bool nearer(float2 at, float near) {
    const uint2 n = gLight.near.Load(int3(int2(floor(at)), 0));
    return n.y != 0u && asfloat(n.x) > 1.02 * near;
}
bool hidden(float2 to, float f, float near) {
    const float2 at = to + float(gLight.margin);
    return nearer(at, near) && nearer(at - f * gLight.motion.Load(int3(int2(floor(at)), 0)), near);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csGlowMoved(uint3 t : SV_DispatchThreadID) {
    const int2 extent = int2(int(gLight.extent & 0xffffu), int(gLight.extent >> 16)), view = extent + 2 * int(gLight.margin);
    const int2 corner = int2(t.xy) * 4 - ((int(gLight.margin) + 3) & ~3);
    if (any(corner >= extent + int(gLight.margin))) return;
    GlowCell sum = GlowCell();
    float2 way = float2(0.0), seen = float2(0.0);  // `seen`: how near it is, and how its distance grows
    for (uint k = 0; k < 16u; ++k) {
        const uint2 at = uint2(k & 3u, k >> 2u);
        const int2 xy = corner + int2(at), on = xy + int(gLight.margin);
        if (any(on < 0) || any(on >= view)) continue;
        // Over 200 is brighter than any look is.
        const float4 glow = min(glowOf(lightAt(uint2(on), uint2(xy), all(xy >= 0) && all(xy < extent)), gLight.level), 200.0);
        const float before = sum.weight;
        sum.add(at, glow);
        if (sum.weight == before) continue;
        float2 motion = gLight.motion.Load(int3(on, 0));
        if (all(motion == 0.0) && (gLight.flags & GLASS_MOVES) != 0u) motion = gLight.glassMotion.Load(int3(on, 0));
        way += (sum.weight - before) * motion;
        const uint2 n = gLight.near.Load(int3(on, 0));
        const float near = n.y != 0u ? asfloat(n.x) : 0.0;
        const float grows = n.y - 1u < gLight.drawn ? dot(gLight.away[n.y - 1u], float4(float2(on) + 0.5, gLight.depth.x + (gLight.depth.z != 0.0 ? gLight.depth.y * near : gLight.depth.y / max(near, 1e-6)), 1.0)) : 0.0;
        seen += (sum.weight - before) * float2(near, grows);
    }
    if (!(sum.weight > 0.0)) return;
    const float2 motion = way / sum.weight, all = motion * (gLight.past.y - gLight.past.x);
    const uint n = uint(clamp(ceil(length(all) * 0.25), 1.0, 1024.0));
    const float2 centre = sum.first / sum.weight, step = all / float(n);
    // Its own spread about its centre, and that of the piece of the way that each part stands for.
    const float3 spread = sum.second / sum.weight - float3(centre * centre, centre.x * centre.y) + float3(step * step, step.x * step.y) * (1.0 / 12.0);
    const float share = 1.0 / float(n), weight = sum.weight * share;
    const uint across = cellsAcross();
    seen /= sum.weight;
    for (uint i = 0; i < n; ++i) {
        const float f = lerp(gLight.past.x, gLight.past.y, (float(i) + 0.5) / float(n));
        const float2 to = float2(corner) + 2.0 + centre + f * motion;
        if (any(to < 0.0) || any(to >= float2(extent))) continue;
        if (n > 1u && seen.x > 0.0 && hidden(to, f, seen.x / max(1.0 + f * seen.y, 1e-3))) continue;
        const uint2 cell = uint2(to) / 4u;
        const float2 p = to - (float2(cell) * 4.0 + 2.0);
        uint* s = gLight.sums + GLOW_SUMS * (cell.y * across + cell.x);
        for (uint c = 0; c < 4u; ++c) give(s + c, sum.sum[c] * share);
        give(s + 4, weight);
        give(s + 5, weight * p.x);
        give(s + 6, weight * p.y);
        give(s + 7, weight * (spread.x + p.x * p.x));
        give(s + 8, weight * (spread.y + p.y * p.y));
        give(s + 9, weight * (spread.z + p.x * p.y));
    }
}

[shader("compute")]
[numthreads(16, 4, 1)]
void csGlowCollect(uint3 t : SV_DispatchThreadID) {
    const uint across = cellsAcross();
    if (t.x >= across || t.y >= gPush.rows) return;
    const uint i = t.y * across + t.x;
    uint* s = gLight.sums + GLOW_SUMS * i;
    GlowCell sum = GlowCell();
    sum.sum = float4(float(s[0]), float(s[1]), float(s[2]), float(s[3])) / SUM_UNIT;
    sum.weight = float(s[4]) / SUM_UNIT;
    sum.first = float2(float(int(s[5])), float(int(s[6]))) / SUM_UNIT;
    sum.second = float3(float(s[7]), float(s[8]), float(int(s[9]))) / SUM_UNIT;
    gLight.records[i] = sum.record();
}
