//! targets spirv
// engine.arrived_kept: the light that comes to a view's places, read from two key instants (kept/arrived.h). A place is one of a thing: it is
// looked for where that thing was at the key's instant, among the key's places about it that stand for it there. Light comes from a way in
// the world, so what is taken is read for the place's normal as it is now, whatever way the thing faced then.
//
// Where both keys show it and agree, what lies between them in time is between them in amount. All else is left to be asked.
#include "there.slang"
#include "keeps_arrived.slang"

struct Keep {
    uint cell;          // pixels on a cell's side
    uint before, after; // two keys, or one twice
    float weight;       // how far to the second
    float apart;        // by how much of the brighter one they may differ,
    float little;       // and by how much more in any case
    float brightBefore, brightAfter;  // what the frame's exposure makes of a key's light
    Finder find;
};
struct Push {
    Keep* f;
    Tables* t;      // key k's `lamps`: its engine.arrived_key
    uint* places;
    uint* asked;
    uint* report;   // the tiles that ask, the places that do, and all that have a surface
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kFindAt = 32u;
Finder* finder() { return (Finder*)(uint64_t(g.f) + kFindAt); }
uint2 size() { return uint2(finder()->camera.width, finder()->camera.height); }

// At what sum of how far apart they are, against what is near, and how differently they face a key's place says nothing of this one;
// and how many of the cell's sides it may lie off its plane.
static const float kSaysNothing = .4, kOff = .75;

struct Taken {
    float sum;
    Arrived light;  // over `sum`; about the place's normal as it is now
};
float greatest(float3 v) { return max(max(v.x, v.y), v.z); }
Arrived recordOf(uint* w) {
    uint r[kArrivedWords];
    [ForceUnroll] for (uint k = 0u; k < kArrivedWords; ++k) r[k] = w[k];
    return unpackArrived(r);
}
Taken takenFrom(uint key, float bright, Whose whose, float3 at, float3 normal) {
    Taken o = {};
    Finder* find = finder();
    float3 then = normal;
    if (!thereIn(find, g.t, key, whose, at, then)) return o;
    const KeyPlace p = find->key[key];
    const float3 way = at - p.camera.origin;
    const bool perspective = p.camera.perspective != 0.0;
    const float deep = perspective ? dot(way, p.ahead.xyz) : 1.0;
    if (!(deep > 0.0)) return o;
    const float2 px = float2(dot(way, p.x.xyz), dot(way, p.y.xyz)) / deep;
    const uint2 of = uint2(p.camera.width, p.camera.height);
    if (any(px < 0.0) || any(px >= float2(of))) return o;
    const uint n = g.f->cell;
    const int2 wide = int2((of + n - 1u) / n);
    const float side = float(n) * (perspective ? p.camera.pixel * deep : p.camera.pixel);
    const float2 middle = px / float(n) - .5;
    const int2 low = int2(floor(middle));
    uint* places = (uint*)g.t->key[key].lamps;
    // Of the four cells about it; where none of these stands for it, of the ring about them. How much each counts, and the heaviest.
    float by[16];
    uint most = 0u;
    int last = 0;
    static const int kTurn[16] = { 5, 6, 9, 10, 1, 2, 4, 7, 8, 11, 13, 14, 0, 3, 12, 15 };
    for (; last < 16; ++last) {
        if (last == 4 && o.sum > 1e-3) break;
        by[last] = 0.0;
        const int2 q = low - 1 + int2(kTurn[last] % 4, kTurn[last] / 4);
        if (any(q < 0) || any(q >= wide)) continue;
        uint* w = places + kArrivedKeyWords * uint(q.y * wide.x + q.x);
        if (arrivedPixel(w[3]) == 0u) continue;
        const float3 off = asfloat(uint3(w[12], w[13], w[14])) - at, axis = fromOctahedral(w[15], 16);
        if (abs(dot(off, then)) > kOff * side) continue;
        const float2 part = saturate(1.0 - abs(middle - float2(q)));
        const float apart = length(off) * arrivedClose(w[2]) + sqrt(max(1.0 - dot(then, axis), 0.0));  // arrived.slang's standsFor
        by[last] = max(part.x * part.y, 1e-3) * saturate(1.0 - apart / kSaysNothing), o.sum += by[last];
        if (by[last] > by[most]) most = uint(last);
    }
    if (!(o.sum > 1e-3)) return o;
    const float3x3 axes = openFrame(normal);
    float4 lobe = float4(0, 0, 1, -1);  // the heaviest one's, for which the others' light is read
    float shines = 0.0;
    for (int i = -1; i < last; ++i) {
        const int which = i < 0 ? int(most) : i;
        if (by[which] <= 0.0) continue;
        const int2 q = low - 1 + int2(kTurn[which] % 4, kTurn[which] / 4);
        uint* w = places + kArrivedKeyWords * uint(q.y * wide.x + q.x);
        const float3 axis = fromOctahedral(w[15], 16);
        const float3x3 its = openFrame(axis);
        const Arrived a = recordOf(w);
        if (i < 0) {
            if (a.lobe.w >= 0.0) lobe = float4(mul(a.lobe.xyz, its), a.lobe.w);
            continue;
        }
        const float much = by[i];
        o.light.matte += much * matteAt(a, axis, normal), o.light.close += much * a.close, o.light.near = max(o.light.near, a.near);
        if (lobe.w >= 0.0 && a.lobe.w >= 0.0) shines += much, o.light.gloss += much * glossAt(a, axis, lobe);
        const float3x3 back = mul(its, transpose(axes));
        for (uint k = 0u; k < kArrivedWays; ++k) {
            const float3 along = mul(back, cellWay(k));
            o.light.way[k] += much * a.way[arrivedCell(normalize(float3(along.xy, max(along.z, 1e-3))))];
        }
    }
    const float share = bright / o.sum;
    o.light.matte *= share, o.light.close /= o.sum;
    for (uint k = 0u; k < kArrivedWays; ++k) o.light.way[k] *= share;
    if (shines > 0.0) o.light.gloss *= bright / shines, o.light.lobe = float4(mul(axes, lobe.xyz), lobe.w);
    else o.light.gloss = o.light.matte, o.light.lobe = float4(0, 0, 1, -1);
    return o;
}
bool agree(float3 a, float3 b) { return greatest(abs(a - b)) <= g.f->apart * max(greatest(a), greatest(b)) + g.f->little; }

groupshared uint groupBits[2];
groupshared uint groupPlaces;
[shader("compute")]
[numthreads(8, 8, 1)]
void csArrivedKept(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane == 0u) groupBits[0] = groupBits[1] = groupPlaces = 0u;
    GroupMemoryBarrierWithGroupSync();
    Keep* f = g.f;
    Finder* find = finder();
    const uint2 wide = (size() + f->cell - 1u) / f->cell;
    if (all(id.xy < wide)) {
        const uint pixel = arrivedPlace(g.k, g.s, size(), f->cell, id.xy);
        uint w[kArrivedWords] = {};
        if (pixel != 0u) {
            InterlockedAdd(groupPlaces, 1u);
            const int2 p = int2(id.xy * f->cell + uint2((pixel - 1u) % f->cell, (pixel - 1u) / f->cell));
            const Surface s = unpackSurface(g.k.Load(int3(p, 0)), g.s.Load(int3(p, 0)), kFirstSurface);
            const Whose whose = whoseIs(find, g.t, s.triangle);
            const float3 at = surfacePoint(&find->camera, p, s);
            Taken a = takenFrom(f->before, f->brightBefore, whose, at, s.normal);
            bool told = a.sum > 1e-3;
            if (told && f->after != f->before) {
                const Taken b = takenFrom(f->after, f->brightAfter, whose, at, s.normal);
                told = b.sum > 1e-3 && agree(a.light.matte, b.light.matte) && (a.light.lobe.w < 0.0 || b.light.lobe.w < 0.0 || agree(a.light.gloss, b.light.gloss));
                if (told) {
                    const float t = f->weight;
                    // The nearer key's lobe, and the light of both read for it.
                    const bool second = t > .5;
                    const float4 lobe = second ? b.light.lobe : a.light.lobe;
                    if (lobe.w >= 0.0) {
                        const float3x3 axes = openFrame(s.normal);
                        const float4 there = float4(mul(lobe.xyz, axes), lobe.w);
                        a.light.gloss = lerp(glossAt(a.light, s.normal, there), glossAt(b.light, s.normal, there), t);
                    } else {
                        a.light.gloss = lerp(a.light.gloss, b.light.gloss, t);
                    }
                    a.light.lobe = lobe;
                    a.light.matte = lerp(a.light.matte, b.light.matte, t), a.light.close = lerp(a.light.close, b.light.close, t), a.light.near = max(a.light.near, b.light.near);
                    for (uint k = 0u; k < kArrivedWays; ++k) a.light.way[k] = lerp(a.light.way[k], b.light.way[k], t);
                }
            }
            if (told) packArrived(a.light, pixel, w);
            else w[3] = pixel << 25, InterlockedOr(groupBits[lane >> 5], 1u << (lane & 31u));
        }
        uint* to = g.places + kArrivedWords * (id.y * wide.x + id.x);
        [ForceUnroll] for (uint k = 0u; k < kArrivedWords; ++k) to[k] = w[k];
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0u) return;
    const uint2 tiles = (wide + 7u) / 8u;
    if (all(group.xy == 0u)) g.asked[1] = g.asked[2] = g.asked[kArrivedOne + 1u] = g.asked[kArrivedOne + 2u] = 1u;
    const uint many = countbits(groupBits[0]) + countbits(groupBits[1]);
    uint* tile = g.asked + kArrivedHead + kArrivedTile * (group.y * tiles.x + group.x);
    tile[0] = groupBits[0], tile[1] = groupBits[1], tile[2] = many;
    if (groupPlaces != 0u) InterlockedAdd(g.report[2], groupPlaces);
    if (many == 0u) return;
    uint n;
    InterlockedAdd(g.asked[kArrivedCount], 1u, n);
    InterlockedAdd(g.asked[kArrivedOne], 1u);
    if ((n & 63u) == 0u) InterlockedAdd(g.asked[0], 1u);
    g.asked[kArrivedHead + kArrivedTile * tiles.x * tiles.y + n] = group.x | group.y << 16;
    InterlockedAdd(g.report[0], 1u), InterlockedAdd(g.report[1], many);
}
