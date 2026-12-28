// What engine.lamp_shares gave a frame, beside the same light asked with many rays a surface: for its tests and
// measurements (cpp/render/shadows/tests/world.h). Lambert's light on the draws' plain colours is all the shading here.
import palladion.gpu.push;
#include "trace.slang"
#ifdef MOVES
uint* copies() { return nullptr; }
#endif
#include "arrives.slang"
#include "many_arrives.slang"

struct Looks {
    float3 fill;
    uint exact;     // rays a surface for each lamp of the first node; 0: none are asked, and that half stays as the other
    float3 behind;
    uint draws;
    float4 light[8];  // by lamp: pre-exposed illuminance, or a panel's luminance
};  // then a colour a draw, and view3d::chunk_draws
struct Seen {
    float4 picture, exact;    // and in w: how many surfaces; their index in the frame's `rest`, or 0
    float4 arrives, arrived;  // at the first surface, of the first node's lamps; and its depth
};
struct CheckPush {
    ShadowFrame* frame;
    Looks* looks;
    Seen* seen;
    uint4* others;  // Surfaces::rest
    uint* rest0;    // LampShares', of two nodes at most
    [MayBeNull] uint* rest1;  // null with one: `where` names no lamp of a second then
    uint where;       // LampShares'; or with kMany, of engine.many_lamps in `many`, `rest0` and `rest1`, each lamp's place in the scene
    uint room;        // records of `rest0`, and of `rest1` where it is another's: a frame that has more is drawn again, and what
    uint aloneRoom;   // lies past them is anybody's. Of kMany's tables, how many lone surfaces they hold
    uint at;          // the dispatch's first pixel, x | y << 16
    CastScene glass;
    CastScene scene;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<uint>> first0;
    DescriptorHandle<Texture2D<uint>> first1;
    DescriptorHandle<Texture2D<uint2>> many;
};
static const uint kMany = 1u << 31;
[[vk::push_constant]] ConstantBuffer<CheckPush> gCheck;

uint scrambled(uint v) {
    v = v * 747796405u + 2891336453u;
    v = (v >> ((v >> 28) + 4u) ^ v) * 277803737u;
    return v >> 22 ^ v;
}
float2 ontoDisc(float2 u) {
    if (all(u == 0.0)) return 0.0;
    const bool wide = abs(u.x) > abs(u.y);
    const float r = wide ? u.x : u.y, turn = wide ? 0.78539816 * (u.y / u.x) : 1.57079633 - 0.78539816 * (u.x / u.y);
    return r * float2(cos(turn), sin(turn));
}
// The place of the pixel, from its middle, where the view sees it on the surface: false where it sees something else.
bool seenAt(ShadowFrame* f, Spot s, uint2 p, float2 pixel, out float3 at) {
    const SurfaceCamera c = f->camera;
    const float2 px = float2(p) + pixel + .5;
    const float3 way = sight(c, px), from = c.origin + (c.perspective == 0.0 ? c.across * px.x + c.down * px.y : float3(0));
    float hit = 0.0;
    at = 0.0;
    if (!stopped<true>(gCheck.scene, f, 0u, from, normalize(way), 1e6, f->mask, hit)) return false;
    at = from + normalize(way) * hit;
    return abs(dot(at - s.at, s.flat)) < 3.0 * s.off;
}
float exactly(ShadowFrame* f, uint lamp, Spot spot, uint2 p, uint rays) {
    // Whole multiples of the powers of the root of x^6 = x + 1, turned by the pixel's own amount.
    const float step[5] = { 0.8812714616335696, 0.7766393890897682, 0.6844301295853426, 0.6031687406857282, 0.5315553977157914 };
    float turn[5];
    uint h = scrambled(p.x + 65536u * p.y + 977u * lamp);
    for (uint k = 0; k < 5; ++k) turn[k] = float((h = scrambled(h)) >> 8) / 16777216.0;
    Asked o = {}, wide = {};  // the other over places it was not seen at, for what is in no structure
    for (uint i = 0; i < rays; ++i) {
        float at[5];
        for (uint k = 0; k < 5; ++k) at[k] = frac(turn[k] + float(i) * step[k]);
        CastPoint a = {};
        a.lamp = float2(at[0], at[1]) * 2.0 - 1.0;
        if (pointsFor(f->lamp[lamp]) == 0u) a.lamp = ontoDisc(a.lamp);
        a.pixel = float2(at[2], at[3]) - 0.5;
        a.moment = at[4];
        Spot there = spot;
        there.across = there.down = 0.0;
        const bool seen = seenAt(f, spot, p, a.pixel, there.at);
        if (seen) ask(gCheck.scene, gCheck.glass, f, lamp, there, a, o);
        else ask(gCheck.scene, gCheck.glass, f, lamp, spot, a, wide);
    }
    if (o.sent <= 0.0) o = wide;
    return o.sent > 0.0 ? o.arrived / o.sent : 1.0;
}
// Of a panel, what its middle would give if it were small.
float3 given(ShadowFrame* f, uint lamp, Spot spot, float4 light) {
    const CastLamp l = f->lamp[lamp];
    const float3 to = l.at - spot.at, way = l.kind == kCastSun ? -l.away : normalize(to);
    const float faces = max(dot(spot.normal, way), 0.0);
    if (l.kind == kCastSun) return light.rgb * faces * 0.318309886;
    if (l.kind == kCastBall) return light.rgb * faces / max(dot(to, to), l.halfU * l.halfU) * 0.318309886;  // of an intensity
    const float leaves = -dot(l.away, way);
    return light.rgb * faces * (l.kind == kCastTwoSided ? abs(leaves) : max(leaves, 0.0)) / dot(to, to) * 1.27323954 * l.halfU * l.halfV;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csCheck(uint3 id : SV_DispatchThreadID) {
    ShadowFrame* f = gCheck.frame;
    Looks* looks = gCheck.looks;
    const uint2 p = id.xy + uint2(gCheck.at & 0xffffu, gCheck.at >> 16);
    if (p.x >= f->camera.width || p.y >= f->camera.height) return;
    float4* colours = (float4*)(looks + 1);
    uint* chunks = (uint*)(colours + looks->draws);
    const Surfaces surfaces = { gCheck.others, gCheck.k, gCheck.s, gCheck.more };
    LampShares shares;
    shares.where[0] = gCheck.where, shares.where[1] = 0u, shares.room = gCheck.room;
    shares.part[0] = { gCheck.rest0, gCheck.first0 };
    shares.part[1] = { gCheck.rest1, gCheck.first1 };
    for (uint k = 2; k < 8; ++k) shares.part[k] = shares.part[0];
    const bool many = (gCheck.where & kMany) != 0u;
    ManyShares of;
    of.across = (f->camera.width + 7u) / 8u, of.down = (f->camera.height + 7u) / 8u;
    of.tiles = (ManyTile*)gCheck.rest1, of.rest = (uint2*)gCheck.rest0, of.first = gCheck.many;
    of.room = gCheck.room, of.aloneRoom = gCheck.aloneRoom;
    of.blocks = uint(sizeof(ManyTile)) * of.across * of.down, of.alone = of.blocks + 4u * 4u * kLampBlockWords * of.across * of.down;
    Seen o = {};
    const uint count = surfaceCount(surfaces, int2(p));
    uint covered = 0u, others = 0u;
    for (uint k = 0; k < count; ++k) {
        const Surface s = surfaceAt(surfaces, int2(p), k);
        const Spot spot = spotOf(f, p, s);
        const float3 base = colours[surfaceDraw(chunks, s)].rgb;
        float3 near = looks->fill, exact = looks->fill;
        if (k == 0u) o.arrives.w = o.arrived.w = s.depth;
        ManyKnown known = {};
        if (many) known = manyAt(of, f->camera, int2(p), s, spot.at);
        const uint mine = lightsOf(f, s.triangle);
        for (uint j = 0; j < f->lamps; ++j) {
            if ((mine >> j & 1u) == 0u) continue;
            float a = 1.0, e = 1.0;
            if (s.lit) {
                const uint place = many ? gCheck.where >> (8u * j) & 63u : lampPlace(shares.where[j >> 2], j);
                if (many) a = hasLamp(known.lamps, place) ? known.share(place).x : 0.0;
                else a = lampArrives(shares.part[(place - 1u) / 3u], shares.room, place, int2(p), s);
                e = looks->exact != 0u && everFaces(f, j, spot) ? exactly(f, j, spot, p, looks->exact) : a;
            }
            const float3 light = given(f, j, spot, looks->light[j]);
            near += light * a, exact += light * e;
            if (k == 0u) o.arrives[j] = a, o.arrived[j] = e;
        }
        if (!s.lit) near = exact = 1.0;
        const float share = float(countbits(s.samples)) / 4.0;
        o.picture.rgb += near * base * share, o.exact.rgb += exact * base * share;
        covered |= s.samples;
        if (k != 0u) ++others;
    }
    const float open = float(4u - countbits(covered)) / 4.0;
    o.picture.rgb += looks->behind * open, o.exact.rgb += looks->behind * open;
    o.picture.w = float(count), o.exact.w = float(others);
    gCheck.seen[p.y * f->camera.width + p.x] = o;
}
