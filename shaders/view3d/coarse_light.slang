//! targets spirv
// The light of a view's surfaces, told at places of two by two pixels and read by the pixels between them.
//
//   csPlaces2  what each surface of the view at half its size (shadows/coarser.slang) sends back of the light that arrives: apart
//              what its matte part sends of white, and what it mirrors for each unit that it mirrors straight on. Neither has the
//              surface's own colour in it.
//   csAnswer   a surface of the view takes both from the places about it that are on its own thing and plane (shadows/joins.slang)
//              and puts its own colour to them, from its own pixel: a print is as fine as it was. Where those places would make
//              it look different by more than `limit`, or where its own normal or roughness is not theirs, it asks for itself, as
//              if this did not exist.
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "lit.slang"

struct Places {
    Shaded* shaded;       // the view's; its Lit lies before it, whose shares are those of the places for csPlaces2
    uint4* coarseRest;    // the surfaces at half the size
    uint4* lightRest;     // csPlaces2's
    uint2* answersRest;   // csAnswer's
    uint* joinsRest;
    uint* told;           // the most records of what is written that were asked for; then of csAnswer's tiles what kTold says
    DescriptorHandle<Texture2D<uint2>> coarseK;
    DescriptorHandle<Texture2D<uint2>> coarseS;
    DescriptorHandle<Texture2D<uint>> coarseMore;
    DescriptorHandle<RWTexture2D<uint4>> light;
    DescriptorHandle<Texture2D<uint4>> lightRead;
    DescriptorHandle<RWTexture2D<float4>> answers;
    DescriptorHandle<Texture2D<uint>> joins;
    uint size;            // of what is written, width | height << 16
    uint room;            // records of what is written
    uint lightRoom;       // of csPlaces2's
    float limit;          // in 1/255 of what a screen shows
};
[[vk::push_constant]] ConstantBuffer<Places> g;

static const float kStraight = .02;  // the least that `mirrored` is told by

// Three numbers of one size in 32 bits: nine each and five for the size.
uint packLight(float3 v) {
    v = clamp(v, 0.0, 65408.0);
    const float most = max(max(v.x, v.y), max(v.z, 1.0 / 65536.0));
    int e = clamp(int(floor(log2(most))) + 16, 0, 31);
    float unit = exp2(float(e - 24));
    if (uint(most / unit + .5) > 511u) ++e, unit *= 2.0;
    const uint3 m = uint3(v / unit + .5);
    return m.x | m.y << 9 | m.z << 18 | uint(e) << 27;
}
float3 unpackLight(uint w) { return float3(w & 511u, w >> 9 & 511u, w >> 18 & 511u) * exp2(float(int(w >> 27) - 24)); }

struct Sent { float3 matte, mirrored; };
void sends(inout Sent o, Scattering s, Lobe lobe, float3 light) {
    const LampLight one = evenLight(s, lobe, light);
    o.matte += one.diffuse * one.light * one.cosine, o.mirrored += one.mirrored * one.light * one.cosine;
}
// lamps_of.slang's litLight, in two; `s` is white where it is matte.
Sent sentBy(Lit* lit, Scattering s, float3 flat, float3 env, float open, uint thing, Surface place, int2 q, Surface own, int2 p, bool leans) {
    Lamp* lamps = (Lamp*)(lit->camera + 1);
#ifdef VIEW_AROUND
    const bool round = true;
#else
    const bool round = false;
#endif
    AroundLight* around = (AroundLight*)(lamps + lit->lamps);
    Lobe lobe = lobeOf(s);
    uint4* shapes = (uint4*)(around + (round ? 1 : 0));
    if (round || lampsNeedShape(lit->kinds & kLitLamps)) {
        const LobeTableAt table = { shapes };
        shapeLobe(lobe, s, table);
    }
    Sent o = (Sent)0;
#ifdef VIEW_AROUND
    const bool apart = (lit->kinds & kApart) != 0u;
    AroundLight seen = *around;
    if (apart) seen = *(AroundLight*)(uint64_t(shapes) + uint64_t(kLobeTableBytes));
    const Round r = roundIn(lit->around, p, own, leans, s.normal.z);
    const float4 asked = mirrorIn(lit->mirror, p, own);
    const float3 even = around->overhead.rgb * r.part.x + around->horizon.rgb * r.part.y + around->ground.rgb * r.part.z;
    const float lean = max(1.0 + dot(around->lean.xyz, s.normal), 0.0);
    const float3 mirrored = skyLight(s, lobe, seen.overhead.rgb, seen.horizon.rgb, seen.ground.rgb).mirrored;
    const float3 gives = withBounces(lobe.reflected, lobe.bounces), filled = gives * (seen.fill.rgb * lean);
    float3 plain = 0.0;
    if (asked.w < 1.0) plain = mirrored * lobeOpen(s, r) + filled * r.part.w;
    if (asked.w > 0.0) plain = lerp(plain, max(mirrored + filled + gives * asked.rgb, 0.0), asked.w);
    o.matte = lobe.matte * (even + around->fill.rgb * (lean * r.part.w)) * open, o.mirrored = plain * open;
#else
    sends(o, s, lobe, env * open);
#endif
    const PixelOn pixel = pixelOn(lit, s.position, flat);
    const uint2 mine = lampsFor(lit, thing);
    for (uint k = 0; k < lit->lamps; ++k) {
        if (!hasLamp(mine, k)) continue;
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k], pixel);
        if (one.cosine <= 0.0) continue;
        const float3 arrives = one.light * (one.cosine * shareAt(lit, k, q, place));
        o.matte += one.diffuse * arrives, o.mirrored += one.mirrored * arrives;
    }
    return o;
}
// What of a surface's look the light at a place holds for: its normal in 22 bits, and its roughness in ten.
uint lookOfPlace(Scattering s) { return octahedral(s.normal, 11) | uint(saturate(sqrt(s.width)) * 1023.0 + .5) << 22; }

bool narrowAt(Lit* lit, int2 q, Surface c) {
    uint nodes = 0u;
    for (uint k = 0; k < lit->lamps; ++k) nodes |= 1u << ((lampPlace(lit->shares.where[k >> 2], k) + 2u) / 3u);
    for (nodes >>= 1u; nodes != 0u; nodes &= nodes - 1u) {
        const LampShare share = lit->shares.part[firstbitlow(nodes)];
        if (narrowIn(c.index == kFirstSurface ? share.first.Load(int3(q, 0)) : c.index < lit->shares.room ? share.rest[c.index] : ~0u)) return true;
    }
    return false;
}
uint4 placeLight(Lit* lit, int2 q, Surface c) {
    if (narrowAt(lit, q, c)) return uint4(0u, 0u, 0u, 2u);
    // A pixel of the four that shows this very surface says what it wears.
    for (uint k = 0; k < 4; ++k) {
        const int2 p = q * 2 + int2(k & 1u, k >> 1);
        const uint count = surfaceCount(lit->surfaces, p);
        for (uint j = 0; j < count; ++j) {
            const Surface own = surfaceAt(lit->surfaces, p, j);
            if (own.triangle != c.triangle || !own.lit) continue;
            Surface f = own;
            f.normal = c.normal;
            Look d;
            bool leans, alone;
            float open;
            Scattering s = scatteringOf(lit->camera, lit, f, p, d, leans, open, alone);
            if (alone) return 0u;
            s.diffuse = 1.0;
            const Sent o = sentBy(lit, s, f.flat, SHADED->step[0].env.rgb, open, drawOf(SHADED, f.triangle), c, q, own, p, leans);
            return uint4(packLight(o.matte), packLight(o.mirrored / max(s.f0, kStraight)), lookOfPlace(s), 1u);
        }
    }
    return 0u;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csPlaces2(uint3 id : SV_DispatchThreadID) {
    const int2 q = int2(id.xy);
    if (any(id.xy >= uint2(g.size & 0xffffu, g.size >> 16))) return;
    Lit* lit = litOf(SHADED);
    const Surfaces places = { g.coarseRest, g.coarseK, g.coarseS, g.coarseMore };
    const uint count = surfaceCount(places, q);
    uint4 first = 0u;
    for (uint k = 0; k < count; ++k) {
        const Surface c = surfaceAt(places, q, k);
        const uint4 light = c.lit ? placeLight(lit, q, c) : 0u;
        if (k == 0u) first = light;
        else if (c.index < g.room) g.lightRest[c.index] = light;
        else InterlockedMax(g.told[0], c.index + 1u);
    }
    g.light.Store(q, first);
}

float3 shown(float3 v) {
    v = saturate(v);
    return select(v < .0031308, 12.92 * v, 1.055 * pow(max(v, 1e-6), 1.0 / 2.4) - .055);
}
// Radiance with alpha 1, or display-linear light with alpha 0; an alpha of -1: this surface asks for itself.
static uint why;  // which rule had it ask, for what is told
float4 answerOf(Lit* lit, Surface f, int2 p, uint word) {
    Look d;
    bool leans, alone;
    float open;
    const Scattering s = scatteringOf(lit->camera, lit, f, p, d, leans, open, alone);
#ifdef VIEW_MATERIALS
    if (alone) return float4(roundHalf3(d.emission.rgb), d.emission.w);
#endif
    if (!f.lit) return float4(roundHalf3(d.base.rgb), ownLight(chunkOf(SHADED, f.triangle).looks) ? 1.0 : 0.0);
    const float4 asks = float4(0, 0, 0, -1);
    why = 0u;
    if ((word & 0xfffu) == 0u || (word >> 16 & 1u) != 0u) return asks;
    const int2 corner = (p - 1) >> 1;
    float3 low = 1e9, high = 0.0, sum = 0.0, normal = 0.0;
    float weight = 0.0, rough = 0.0;
    const float3 straight = max(s.f0, kStraight);
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        const uint which = word >> 3u * k & 7u;
        if (which == 0u) continue;
        const int2 q = corner + int2(k & 1u, k >> 1);
        uint4 v;
        if (which == 1u) v = g.lightRead.Load(int3(q, 0));
        else {
            const uint at = g.coarseMore.Load(int3(q, 0)) + which - 2u;
            v = at < g.lightRoom ? g.lightRest[at] : 0u;
        }
        why = 1u;
        if (v.w == 2u) return asks;
        if (v.w == 0u) continue;
        const float w = ((k & 1u) != (uint(p.x) & 1u) ? 3.0 : 1.0) * ((k >> 1) != (uint(p.y) & 1u) ? 3.0 : 1.0);
        const float3 one = s.diffuse * unpackLight(v.x) + straight * unpackLight(v.y);
        low = min(low, one), high = max(high, one), sum += one * w;
        normal += fromOctahedral(v.z, 11) * w, rough += float(v.z >> 22) * w, weight += w;
    }
    why = 2u;
    if (weight < 9.0) return asks;  // the nearest is not of it, so it ends between them
    const float3 apart = shown(high + s.emitted) - shown(low + s.emitted);
    why = 3u;
    if (max(apart.x, max(apart.y, apart.z)) > g.limit / 255.0) return asks;
    const float own = sqrt(s.width);
    why = 4u;
    if (abs(rough / weight / 1023.0 - own) > .02 + .1 * own) return asks;
    // A highlight on a round thing may be narrower than a place, and those about it agree that there is none: where their normals
    // turn by a good part of the lobe's own width, no four of them say where it lies.
    normal /= weight;
    const float turns = max(1.0 - dot(normal, normal), 0.0), lobe = max(.3 * s.width, .003);
    why = 5u;
    if (turns > lobe * lobe) return asks;
    if (leans) {
        const float3 off = normal - s.normal;
        const float most = .015 + .06 * s.width;
        why = 6u;
        if (dot(off, off) > most * most) return asks;
    }
    return float4(roundHalf3(s.emitted + sum / weight), 1.0);
}
// What csAnswer says of a frame, by tiles of 8 x 8, after how many records it wanted: surfaces that ask for themselves, all lit
// surfaces, and those whose places are known not to do before any light is asked; then of the tiles where these are more than
// half, and of those where the ones that ask are, how many there are, their surfaces, and which of those ask.
groupshared Atomic<uint> gAsk, gAll, gKnown, gWhy[7];
bool knownToAsk(uint word) {
    if ((word >> 16 & 1u) != 0u) return true;
    return (word & 0xfffu) == 0u;
}
bool nearestIsOther(uint word, int2 p) {
    const uint k = (uint(p.x) & 1u ^ 1u) | (uint(p.y) & 1u ^ 1u) << 1;
    return (word >> 3u * k & 7u) == 0u;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAnswer(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    if (lane == 0u) gAsk.store(0u), gAll.store(0u), gKnown.store(0u);
    if (lane < 7u) gWhy[lane].store(0u);
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy < uint2(g.size & 0xffffu, g.size >> 16))) {
        const int2 p = int2(id.xy);
        Lit* lit = litOf(SHADED);
        const uint word = g.joins.Load(int3(p, 0)), count = surfaceCount(lit->surfaces, p);
        float4 first = 0.0;
        uint ask = 0u, all = 0u, known = 0u;
        for (uint k = 0; k < count; ++k) {
            const Surface f = surfaceAt(lit->surfaces, p, k);
            const uint w = k == 0u ? word : g.joinsRest[f.index];
            const float4 a = answerOf(lit, f, p, w);
            if (a.w < 0.0) ++ask, gWhy[why].add(1u);
            if (f.lit) ++all, known += knownToAsk(w) || nearestIsOther(w, p) ? 1u : 0u;
            if (k == 0u) first = a;
            else if (f.index < g.room) g.answersRest[f.index] = uint2(packHalf2(a.x, a.y), packHalf2(a.z, a.w));
            else InterlockedMax(g.told[0], f.index + 1u);
        }
        g.answers.Store(p, first);
        if (ask != 0u) gAsk.add(ask);
        if (all != 0u) gAll.add(all);
        if (known != 0u) gKnown.add(known);
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0u) return;
    [ForceUnroll] for (uint r = 0; r < 7; ++r) if (gWhy[r].load() != 0u) InterlockedAdd(g.told[10u + r], gWhy[r].load());
    const uint ask = gAsk.load(), all = gAll.load(), known = gKnown.load();
    if (all == 0u) return;
    InterlockedAdd(g.told[1], ask), InterlockedAdd(g.told[2], all), InterlockedAdd(g.told[3], known);
    if (2u * known > all) InterlockedAdd(g.told[4], 1u), InterlockedAdd(g.told[5], all), InterlockedAdd(g.told[6], ask);
    if (2u * ask > all) InterlockedAdd(g.told[7], 1u), InterlockedAdd(g.told[8], all), InterlockedAdd(g.told[9], ask);
}
