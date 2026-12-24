//! targets spirv
// How much of the light from all round arrives at what a view's surfaces mirror of it, by rays along their lobes, where the
// eight numbers that the sky's node says of a place (sky/parts.slang's Opens) can't tell: a lobe narrower than those hold
// (cpp/render/sky/mirror.h says what goes in and comes out). The rays are GGX's visible normals', and what they find open is
// a share of what the same rays would find were nothing in the way: with nothing there the light is the closed form's, exactly.
//
//   csFirst  every surface that asks sends a few rays
//   csJudge  those whose rays disagree, or a neighbour's with theirs, are listed
//   csOwn    and send many
//
// Nothing is taken from a neighbour, so what is left of the noise is as fine as a pixel. A pixel's rays are the same in every
// frame. Each has a moment of the shutter to itself.
#define VIEW_AROUND
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "lit.slang"
#include "rays/let_by.slang"

typedef DescriptorHandle<RaytracingAccelerationStructure> CastScene;

// In stream memory; mirror.cpp's MirrorFrame. After it, where something is translucent, view3d::Takes.
struct MirrorFrame {
    SurfaceCamera camera;
    AroundLight light;
    uint first, own;   // rays of a surface, and of one that is listed
    uint mask;         // the shutter's moments that the view shows
    uint room;         // records of the pixels' other surfaces
    uint list;         // surfaces that may be listed
    float reach;       // metres: what stands further off takes nothing of a fill
    uint pad0, pad1;
};
struct Mirror {
    MirrorFrame* frame;
    Shaded* shaded;
    uint* own;           // the list's dispatch, and the counts below; then the surfaces, two words each
    uint2* state;        // by pixel, then by Surface::index: what csFirst found
    uint4* others;       // Surfaces::rest
    uint2* rest;         // the product's
    uint4* roundRest;    // what the sky's node says: LitRound's
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> part, a, b;
    DescriptorHandle<WTexture2D<float4>> light;
    CastScene scene;
    uint roundRoom, pad;
};
[[vk::push_constant]] ConstantBuffer<Mirror> g;

static const uint kOwnHead = 16u;  // words
static const uint kCount = 4u, kRest = 5u, kGiven = 6u, kAsked = 8u;

uint2 size() { return uint2(g.frame->camera.width, g.frame->camera.height); }
uint stateAt(uint2 p, uint index) { return index == kFirstSurface ? p.y * size().x + p.x : size().x * size().y + index; }

// ---- who asks -----------------------------------------------------------------------------------------------------

// From the first width of a lobe (GGX's alpha) on what the eight numbers say comes in, and at the second it is all there is;
// and the share of an even light that is mirrored: under the first it is not seen, from the second on it counts in full.
static const float kNarrow = .15, kWide = .3, kLittle = .08, kMuch = .2;

struct Asking {
    float weight;     // of what the rays say; 0: it asks for nothing
    float4 told;      // what is known without them, as the product has it
    Scattering s;
    float3 flat;
    float3 at, across, down;  // where the rays begin: on the surface, off itself; and over which part of the pixel
};
Asking askingOf(uint2 p, Surface f) {
    Asking o = (Asking)0;
    MirrorFrame* v = g.frame;
    if (!f.lit) return o;
    DrawRec d = SHADED->draws[drawOf(SHADED, f.triangle)];
    if (!hasImages(d) && d.emission.w * d.emission.w >= kWide) return o;
    const LitRound at = { g.roundRest, g.part, g.a, g.b, g.roundRoom, 0u };
    Round round = roundIn(at, int2(p), f, false, 0.0);
    if (allOpen(round) && round.part.w >= .997) return o;
    const Scattering s = scatteringOf(&v->camera, f, int2(p), d);
    const Lobe lobe = lobeOf(s);
    const float mirrors = dot(lobe.reflected * lobe.bounces, float3(1)), share = mirrors / max(mirrors + dot(lobe.matte, float3(1)), 1e-6);
    o.weight = (1.0 - smoothstep(kNarrow, kWide, s.width)) * smoothstep(kLittle, kMuch, share);
    if (o.weight <= 0.0) return o;
    if (leansBy(d)) round.part = leantSky(round.part, f.normal.z, s.normal.z);
    o.told = float4(lobeOpen(s, round), round.part.w);
    o.s = s, o.flat = f.flat;
    // A ray begins off its surface by eight of the last bits that the place is told in, and a tenth of a pixel, as the
    // sky's do (sky/around.slang).
    const SurfaceCamera c = v->camera;
    const float2 px = float2(p) + f.place;
    const float3 way = c.perspective != 0.0 ? c.ahead + c.across * px.x + c.down * px.y : c.ahead;
    const float scale = c.perspective != 0.0 ? f.depth : 1.0, into = 1.0 / min(dot(way, f.flat), -.06 * length(way));
    o.across = c.across * scale, o.down = c.down * scale;
    o.across -= way * (dot(o.across, f.flat) * into), o.down -= way * (dot(o.down, f.flat) * into);
    const float3 large = max(abs(s.position), abs(c.origin));
    o.at = s.position + f.flat * max(8.0 / 8388608.0 * max(max(large.x, large.y), max(large.z, f.depth)), .1 * sqrt(min(dot(o.across, o.across), dot(o.down, o.down))));
    if (f.samples != 15u) o.across = o.down = 0.0;
    return o;
}

// ---- the rays -----------------------------------------------------------------------------------------------------

struct Hit {
    float through;       // of light from beyond all things
    float fill;          // of a fill: what each thing on the way leaves of it by how far off it stands
    float far;           // of the first thing that blocks, which the rest is of
    uint draw, triangle; // the triangle by its place in the draw
    float2 corner;
};
float leaves(float t, float reach) { return t < reach ? .5 * t / reach : 1.0; }
#ifdef GLASS
uint takes(uint draw, uint triangle, float2 corner, float3x4 placed, float wide) {
    const uint word = ((uint*)(g.frame + 1))[draw];
    return imaged(word) ? takenAt(uint64_t(g.frame), word, triangle, corner, placed, wide) : word;
}
#endif
Hit hitOf(float3 from, float3 way, uint moment, float width) {
    RayDesc r;
    r.Origin = from, r.Direction = way, r.TMin = 0.0, r.TMax = 1e6;
    Hit o = { 1.0, 1.0, 1e9, 0u, 0u, 0.0 };
#ifdef GLASS
    bool some = false;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(g.scene, RAY_FLAG_NONE, moment, r);
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            const uint take = takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), width * q.CandidateTriangleRayT());
            if (take >= kTakesAll) q.CommitNonOpaqueTriangleHit();
            else some = some || take != 0u;
        }
#else
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(g.scene, RAY_FLAG_NONE, moment, r);
    q.Proceed();
#endif
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
        o.through = 0.0, o.far = q.CommittedRayT(), o.fill = leaves(o.far, g.frame->reach);
        o.draw = q.CommittedInstanceID() + q.CommittedGeometryIndex(), o.triangle = q.CommittedPrimitiveIndex(), o.corner = q.CommittedTriangleBarycentrics();
    }
#ifdef GLASS
    if (some) {  // what the layers before it take, in whole numbers, whose sums are the same in any order
        uint took = 0u, filled = 0u;
        r.TMax = min(o.far, 1e6);
        RayQuery<RAY_FLAG_CULL_OPAQUE> l;
        l.TraceRayInline(g.scene, RAY_FLAG_NONE, moment, r);
        while (l.Proceed())
            if (l.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && l.CandidateTriangleRayT() < o.far) {
                const float t = l.CandidateTriangleRayT();
                const uint take = takes(l.CandidateInstanceID() + l.CandidateGeometryIndex(), l.CandidatePrimitiveIndex(), l.CandidateTriangleBarycentrics(), l.CandidateObjectToWorld3x4(), width * t);
                took = min(took + take, kTakesAll);
                filled += uint(-log2(max(1.0 - (1.0 - lets(take)) * (1.0 - leaves(t, g.frame->reach)), 1e-6)) * float(kTakes) + .5);
            }
        o.through *= lets(took), o.fill *= lets(filled);
    }
#endif
    return o;
}

// The `n`th of the shutter's moments that the view shows, as the structure's bit.
uint momentOf(uint n) {
    uint all = g.frame->mask;
    for (n %= max(countbits(all), 1u); n != 0u; --n) all &= all - 1u;
    return all & (0u - all);
}
// By pixel, two numbers from 0 to 1 that differ from all the neighbours'.
float2 offsetOf(uint2 p) {
    const float2 at = float2(p & 1023u), by = float2(.06711056, .00583715);
    return frac(52.9829189 * frac(float2(dot(at, by), dot(at + 5.588238 * 7.0, by.yx))));
}
float smith(float a2, float z) { return .5 * sqrt(1.0 + a2 * max(1.0 / (z * z) - 1.0, 0.0)) - .5; }

struct Heard {
    float3 open, all;   // of the sky, of all that the lobe would have of it
    float filled, fill; // of a fill
    float2 low, high;   // the least and the most that a way let through, of each
};
Heard ask(Asking v, uint2 p, uint count) {
    Heard o = (Heard)0;
    o.low = 1.0;
    const Scattering s = v.s;
    const AroundLight sky = g.frame->light;
    const float3x3 axes = openFrame(s.normal);
    float3 eye = mul(axes, s.toEye);
    eye = normalize(float3(eye.xy, max(eye.z, 1e-3)));
    const float a2 = s.width * s.width, mine = smith(a2, eye.z);
    const float3 stretched = normalize(float3(eye.xy * s.width, eye.z));
    const float2 offset = offsetOf(p);
    const uint turn = uint(offset.x * 8.0);
    for (uint i = 0; i < count; ++i) {
        const float2 u = frac(offset + (float(i) + .5) * float2(.7548776662, .5698402910));
        const float z = (1.0 - u.y) * (1.0 + stretched.z) - stretched.z, round = 6.28318531 * u.x;
        const float side = sqrt(saturate(1.0 - z * z));
        const float3 c = float3(side * cos(round), side * sin(round), z) + stretched;
        const float3 slope = normalize(float3(c.xy * s.width, max(c.z, 1e-6)));
        const float with = max(dot(eye, slope), 0.0);
        const float3 local = 2.0 * with * slope - eye;
        if (local.z <= 0.0) continue;
        const float edge = 1.0 - with, edge2 = edge * edge;
        const float3 f = (s.f0 + (1.0 - s.f0) * (edge2 * edge2 * edge)) * ((1.0 + mine) / (1.0 + mine + smith(a2, local.z)));
        float3 way = normalize(mul(local, axes));
        // Under the triangle's own plane there is only the surface itself, which a smooth normal does not have there.
        const float under = dot(way, v.flat);
        if (under < 1e-3) way = normalize(way + v.flat * (1e-3 - under));
        const float2 place = frac(offset.yx + (float(i) + .5) * float2(.8191725134, .6710436067)) - .5;
        const Hit hit = hitOf(v.at + v.across * place.x + v.down * place.y, way, momentOf(i + turn), s.width);
        const float3 of = f * skyRadiance(way.z, sky.overhead.rgb, sky.horizon.rgb, sky.ground.rgb);
        const float filling = (f.x + f.y + f.z) * max(1.0 + dot(sky.lean.xyz, way), 0.0);
        o.all += of, o.open += of * hit.through;
        o.fill += filling, o.filled += filling * hit.fill;
        const float2 gets = float2(hit.through, hit.fill);
        o.low = min(o.low, gets), o.high = max(o.high, gets);
    }
    return o;
}
// As shares; where a lobe has none of the light, as `told`.
float4 sharesOf(Heard h, float4 told) {
    return float4(select(h.all > 1e-9, h.open / max(h.all, 1e-9), told.rgb), h.fill > 1e-9 ? h.filled / h.fill : told.w);
}

void keep(uint2 p, uint index, float4 v) {
    if (index == kFirstSurface) g.light.Store(int2(p), v);
    else g.rest[index] = packAround(v);
}

groupshared uint groupRest, groupAsked;
static const uint kAsks = 1u << 31, kUnsure = 1u << 30;
static const float kDiffer = .12;  // shares that are this far apart are of an edge

[shader("compute")]
[numthreads(8, 8, 1)]
void csFirst(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    if (at == 0u) groupRest = 0u, groupAsked = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) g.own[1] = g.own[2] = 1u, g.own[kGiven] = g.frame->list, g.own[kGiven + 1u] = g.frame->room;
    if (all(id.xy < size())) {
        const uint2 p = id.xy;
        const Surfaces surfaces = { g.others, g.k, g.s, g.more };
        const uint count = surfaceCount(surfaces, int2(p));
        if (count == 0u) keep(p, kFirstSurface, kNotAsked), g.state[stateAt(p, kFirstSurface)] = 0u;
        for (uint k = 0; k < count; ++k) {
            const Surface f = surfaceAt(surfaces, int2(p), k);
            if (k != 0u) InterlockedMax(groupRest, f.index + 1u);
            if (k != 0u && f.index >= g.frame->room) break;
            const Asking v = askingOf(p, f);
            float4 light = kNotAsked;
            uint2 state = 0u;
            if (v.weight > 0.0) {
                InterlockedAdd(groupAsked, 1u);
                const Heard h = ask(v, p, g.frame->first);
                const float4 found = sharesOf(h, v.told);
                light = lerp(v.told, found, v.weight);
                const uint2 is = uint2(saturate(float2(dot(found.rgb, float3(1.0 / 3.0)), found.w)) * 16383.0 + .5);
                state = uint2(kAsks | (any(h.high - h.low > kDiffer) ? kUnsure : 0u) | is.x << 14 | is.y, octahedral(v.s.normal, 14));
            }
            g.state[stateAt(p, f.index)] = state;
            keep(p, f.index, light);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at != 0u) return;
    if (groupRest != 0u) InterlockedMax(g.own[kRest], groupRest);
    if (groupAsked != 0u) InterlockedAdd(g.own[kAsked], groupAsked);
}

bool unsure(uint2 p, uint2 is) {
    if ((is.x & kUnsure) != 0u) return true;
    const float2 mine = float2(is.x >> 14 & 16383u, is.x & 16383u);
    const float3 normal = fromOctahedral(is.y, 14);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const int2 q = int2(p) + int2(x, y);
            if (any(q < 0) || any(q >= int2(size()))) continue;
            const uint2 s = g.state[stateAt(uint2(q), kFirstSurface)];
            if ((s.x & kAsks) == 0u || dot(fromOctahedral(s.y, 14), normal) < .97) continue;
            if (any(abs(float2(s.x >> 14 & 16383u, s.x & 16383u) - mine) > kDiffer * 16383.0)) return true;
        }
    return false;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csJudge(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size())) return;
    const uint2 p = id.xy;
    const uint count = g.k.Load(int3(p, 0)).y >> 28, more = count > 1u ? g.more.Load(int3(p, 0)) : 0u;
    for (uint k = 0; k < count; ++k) {
        const uint index = k == 0u ? kFirstSurface : more + k - 1u;
        if (k != 0u && index >= g.frame->room) return;
        const uint2 is = g.state[stateAt(p, index)];
        if ((is.x & kAsks) == 0u || !unsure(p, is)) continue;
        uint o;
        InterlockedAdd(g.own[kCount], 1u, o);
        if (o >= g.frame->list) continue;  // the frame is drawn again
        InterlockedMax(g.own[0], (o + 64u) / 64u);
        g.own[kOwnHead + 2u * o] = p.x | p.y << 16, g.own[kOwnHead + 2u * o + 1u] = k;
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csOwn(uint3 id : SV_DispatchThreadID) {
    if (id.x >= min(g.own[kCount], g.frame->list)) return;
    const uint at = g.own[kOwnHead + 2u * id.x];
    const uint2 p = uint2(at & 0xffffu, at >> 16);
    const Surfaces surfaces = { g.others, g.k, g.s, g.more };
    const Surface f = surfaceAt(surfaces, int2(p), g.own[kOwnHead + 2u * id.x + 1u]);
    const Asking v = askingOf(p, f);
    keep(p, f.index, lerp(v.told, sharesOf(ask(v, p, g.frame->own), v.told), v.weight));
}
