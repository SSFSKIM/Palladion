//! targets spirv
// What is seen in a view's clear solids (scene::Clear), by rays that go on at every face both ways, mirrored and bent, the strongest
// first, as many as a frame allows (cpp/render/clear/clear.h says what goes in and comes out; the study that found this form and
// measured it against exact pictures: docs/doperpowers/ledgers/2026-12-25-3d-picture-study-14-clear-solids.md).
//
// A way ends on a thing that isn't clear, on a lamp or on the sky. Of a thing that the view shows it takes the light that arrives there from the
// view, which has it; of any other that light is worked out where the way met it. What a frame's rays leave over takes the
// body's own fill: what comes to its surface from outside, a + b . d for each colour, found by a few hundred rays of its own and not from the picture.
// A way that brings little is followed by one of four neighbours for all of them. Where the pixels about one end elsewhere than it
// does, it asks at more of its places.
//
//   csBodies  a record of each clear solid
//   csSeen    the light that arrives at the view's first surfaces, and what they show
//   csSofter  that picture softer and softer, for dull faces (VIEW_DULL)
//   csFill    each solid's fill
//   csFirst   the pixels that show something clear are listed, each by its first surface
//   csFollow  and followed
//   csAgain   those that ended elsewhere than their neighbours do are listed at more places, and the pixels' other surfaces
//   csFollow  and followed
//   csMissed  the ends that the view doesn't show
//   csJoin    what neighbours have found is shared, and each surface has its light
#define VIEW_AROUND
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "lit.slang"
#include "light/ways.slang"
#define MET_WORDS words()
#define MET_THINGS g.frame->things
#define MET_ROWS table()->rows
#include "view3d/met.slang"

typedef DescriptorHandle<RaytracingAccelerationStructure> Things;

// In stream memory; clear.cpp's. After it, at places told in words from its beginning, are the view's SurfaceCamera with the lamps, the sky
// and the lobes' table as lit_step::put leaves them; the solids; and what a hit is of (met.slang).
struct ClearFrame {
    uint lit, lamps, lights;  // SurfaceCamera; how many lamps; which light what (light/reach.slang), 0: every one all
    uint sky;                 // 1: an AroundLight follows the lamps; 0: the step's even light is all there is
    uint shaped;              // 1: and after it the lobes' table
    uint things;
    uint2 casts;              // LampShares::where
    uint of;                  // a word a draw: one more than which solid it is, 0 for none
    uint solids, count;       // Solid, so many
    uint faces;               // rays for a pixel's first place at most,
    uint places;              // and for any other
    float least, leastThere;  // a way that brings less than so much is left to the fill: of the first place, of the others
    float shared;             // and one that brings less than this is followed by one of four neighbours
    uint more;                // at how many more of its places a pixel asks; 2 or 4
    uint all;                 // 1: every pixel does
    uint listed, missed;      // how many the lists hold: the second one of places, and that of ends that the view doesn't show
    uint room;                // records of the product's rest
    uint moment;              // of the shutter, as the structure's bit
    float near;               // along the camera's axis: what lies before it isn't seen
    uint pixels;              // how many the first list holds
};
struct Solid {  // what the CPU knows of one
    uint draw, triangles;
    float ior, depth;  // the length after which white light has the solid's colour
    uint rank;         // where several hold a place the one of the highest counts: the smaller one
    uint pad0, pad1, pad2;
};
// All that a way needs of one, in one read.
struct Body {
    uint* vertices;
    uint* indices;
    float3 absorbs;
    float ior;
    float width;       // of its faces' lobe, GGX's alpha; 0: polished
    uint rank, draw, pad;
};
struct SeenAt {        // a pixel's first surface: how much arrives, over what a white matte one would send of it
    half3 lamps;
    half share;        // how much of the lamps' light arrives, for what a thing mirrors of them
    half3 round;
    half pad;
    float z;           // 0: there is none that is lit
    uint draw, normal; // the triangle's own, octahedral, 16 bits an axis
};
struct Missed { float3 from; float far; float3 way; uint to; half3 through; uint16_t body; };  // an end that the view doesn't show, and where its light goes
struct ClearTable {
    uint4* frontRest;  // the solids' nearest surfaces, Surfaces
    uint4* seenRest;   // the opaque things'
    uint4* roundRest;
    uint2* mirrorRest;
    uint2* rest;       // the product's
    DescriptorHandle<Texture2D<uint2>> frontK, frontS, seenK, seenS;
    DescriptorHandle<Texture2D<uint>> frontMore, seenMore;
    DescriptorHandle<Texture2D<float4>> part, a, b, mirror;
    DescriptorHandle<WTexture2D<float4>> light;
    DescriptorHandle<WTexture2D<float>> near;
    Things scene;      // all that a view shows
    uint roundRoom, mirrorRoom, room;  // records of theirs
    uint has;          // 1: roundRest and what goes with it, 2: mirror
    LampShares shares;
    uint64_t* rows;
};
// The counts before the lists: how many the first one has, the second, and the ends that were missed; how many of `rest` there are; and then
// how many of each are held.
static const uint kHead = 8u, kMissedCount = 2u, kRestCount = 3u, kRooms = 4u;
struct Clear {
    ClearFrame* frame;
    Shaded* shaded;
    ClearTable* table;
    uint* lists;       // kHead words, the first list with `pixels`, the second with `listed`
    Body* bodies;
    SeenAt* seen;
    uint* soft;        // two words a cell: the picture as it is shown, then each level of half the size
    float4* fills;     // four a solid
    uint* sums;        // Slots, in kUnits of light
    Missed* missed;
    uint* ends;        // two words a pixel: what its first place ended on, 0: it shows nothing clear; and its place in the first list
    uint* groups;      // three words for each of the lists, and one between: its dispatch
    uint pass;         // csSofter's level, csFollow's and csGroups' list
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<Clear> g;

uint* words() { return (uint*)g.frame; }
ClearTable* table() { return g.table; }
SurfaceCamera* camera() { return (SurfaceCamera*)(words() + g.frame->lit); }
Lamp* lamps() { return (Lamp*)(camera() + 1); }
AroundLight* sky() { return (AroundLight*)(lamps() + g.frame->lamps); }
LobeTableAt lobes() {
    LobeTableAt o = { (uint4*)(sky() + g.frame->sky) };
    return o;
}
Lobe shapedLobe(Scattering s) {
    Lobe o = lobeOf(s);
    if (g.frame->shaped != 0u) shapeLobe(o, s, lobes());
    return o;
}
uint2 size() { return uint2(camera()->width, camera()->height); }
uint pixelOf(int2 p) { return uint(p.y) * size().x + uint(p.x); }
uint solidOf(uint draw) { return (words() + g.frame->of)[draw] - 1u; }  // ~0: it isn't clear
Surfaces fronts() { Surfaces o = { table()->frontRest, table()->frontK, table()->frontS, table()->frontMore }; return o; }
Surfaces opaque() { Surfaces o = { table()->seenRest, table()->seenK, table()->seenS, table()->seenMore }; return o; }
float bright(float3 c) { return dot(c, float3(0.2627, 0.678, 0.0593)); }
uint mixed(uint v) { const uint s = v * 747796405u + 2891336453u, w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u; return (w >> 22u) ^ w; }
float unit(uint v) { return float(v >> 8) * (1.0 / 16777216.0); }

// ---- sums ---------------------------------------------------------------------------------------------------------------
// Whole numbers, so that they are the same in whatever order they come in. By the pixels' places in the first list, three words each: the first
// surface's first place; its other places; what the ways that are shared brought at the first place, at the others. Then the pixels' other
// surfaces, by their records' places.
static const float kUnits = 16384.0;
static const uint kOwn = 0u, kOthers = 1u, kShared = 2u, kSharedOthers = 3u, kSums = 4u;
uint sumAt(uint of, uint slot) { return (of * g.frame->pixels + slot) * 3u; }
uint sumOfOther(uint index) { return (kSums * g.frame->pixels + index) * 3u; }
void addTo(uint at, float3 light) {
    const uint3 v = uint3(clamp(light, 0.0, 60000.0) * kUnits + 0.5);
    if (v.x != 0u) InterlockedAdd(g.sums[at], v.x);
    if (v.y != 0u) InterlockedAdd(g.sums[at + 1u], v.y);
    if (v.z != 0u) InterlockedAdd(g.sums[at + 2u], v.z);
}
float3 sumIn(uint at) { return float3(g.sums[at], g.sums[at + 1u], g.sums[at + 2u]) / kUnits; }

// ---- the solids ------------------------------------------------------------------------------------------------------------

static const float kPolished = 0.00201;
[shader("compute")]
[numthreads(16, 1, 1)]
void csBodies(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.frame->count) return;
    const Solid s = ((Solid*)(words() + g.frame->solids))[t.x];
    const Chunk chunk = chunkOf(SHADED, (words() + g.frame->things)[3u * s.draw]);
    const Mesh mesh = ((Mesh*)(SHADED + 1))[chunk.mesh];
    const Look look = lookOf(chunk);
    Body o;
    o.vertices = mesh.vertices, o.indices = mesh.indices + chunk.indices;
    o.absorbs = -log(clamp(look.base.rgb, 1e-4, 1.0)) / max(s.depth, 1e-9);
    const float width = look.emission.w * look.emission.w;
    o.ior = s.ior, o.width = width <= kPolished ? 0.0 : width, o.rank = s.rank, o.draw = s.draw, o.pad = 0u;
    g.bodies[t.x] = o;
}

// The solids that a way is in, ten bits each, the one that counts lowest.
struct Held {
    uint w;
    uint rules() { return w & 1023u; }  // kNobody: none
    bool holds(uint k) { return (w & 1023u) == k || (w >> 10 & 1023u) == k || (w >> 20 & 1023u) == k; }
    Held without(uint k) {
        Held o;
        o.w = (w & 1023u) == k ? w >> 10 | 1023u << 20 : (w >> 10 & 1023u) == k ? (w & 1023u) | (w >> 10 & 0xffc00u) | 1023u << 20 : (w >> 20 & 1023u) == k ? w | 1023u << 20 : w;
        return o;
    }
    Held with(uint k, uint rank) {
        if (holds(k)) return this;
        const uint a = w & 1023u, b = w >> 10 & 1023u;
        Held o;
        if (a == 1023u || rank > g.bodies[a].rank) o.w = k | (w & 0xfffffu) << 10;
        else if (b == 1023u || rank > g.bodies[b].rank) o.w = a | k << 10 | b << 20;
        else o.w = (w & 0xfffffu) | k << 20;
        return o;
    }
};
static const uint kNobody = 1023u, kNone = 0x3fffffffu;

struct Face { float3 at, n, flat; bool within; uint facet; };  // facet: another number for each flat face of a cut stone; 0 for a smooth one
Face faceOf(Body body, uint triangle, float2 corner, float3x4 placed, float3 back) {
    Placed place;
    place.x = placed._m00_m10_m20, place.y = placed._m01_m11_m21, place.z = placed._m02_m12_m22, place.at = placed._m03_m13_m23;
    place.side = dot(cross(place.x, place.y), place.z) < 0.0 ? -1.0 : 1.0, place.mirrored = false;
    uint* i = body.indices + 3u * triangle;
    uint* a = body.vertices + 6u * i[0];
    uint* b = body.vertices + 6u * i[1];
    uint* c = body.vertices + 6u * i[2];
    const float3 pa = words3(a), pb = words3(b), pc = words3(c);
    const uint3 na = uint3(a[3], a[4], a[5]), nb = uint3(b[3], b[4], b[5]), nc = uint3(c[3], c[4], c[5]);
    Face o;
    o.at = place.point(pa + (pb - pa) * corner.x + (pc - pa) * corner.y);
    o.flat = normalize(cross(place.way(pb - pa), place.way(pc - pa)) * place.side);
    o.n = normalize(place.normal(asfloat(na) * (1.0 - corner.x - corner.y) + asfloat(nb) * corner.x + asfloat(nc) * corner.y));
    o.facet = all(na == nb) && all(nb == nc) ? mixed(octahedral(o.flat, 16) & 0xfff8fff8u) : 0u;
    o.within = dot(o.flat, back) < 0.0;
    if (o.within) o.flat = -o.flat, o.n = -o.n;
    return o;
}
// How much of light without a polarisation a smooth face mirrors, exactly; c: the cosine on the side it comes from, eta: that side's index over the
// other's.
float mirroredShare(float c, float eta) {
    const float s2 = eta * eta * (1.0 - c * c);
    if (s2 >= 1.0) return 1.0;
    const float t = sqrt(1.0 - s2), a = (eta * c - t) / (eta * c + t), b = (c - eta * t) / (c + eta * t);
    return 0.5 * (a * a + b * b);
}
struct Turns { float3 back, on; float share; };  // the two ways on, and how much goes back
Turns turnsAt(float3 flat, float3 v, float eta, float3 h) {
    Turns o;
    const float c = saturate(dot(v, h));
    o.back = 2.0 * c * h - v;
    if (dot(o.back, flat) <= 0.0) o.back = normalize(o.back - flat * (dot(o.back, flat) - 1e-4));
    o.share = mirroredShare(c, eta);
    o.on = normalize(h * (eta * c - sqrt(max(1.0 - eta * eta * (1.0 - c * c), 0.0))) - v * eta);
    if (dot(o.on, flat) >= 0.0) o.on = normalize(o.on - flat * (dot(o.on, flat) + 1e-4));
    return o;
}
float slack(float3 at) { const float3 far = abs(at - camera()->origin), large = abs(at); return 2.5e-6 * max(max(max(large.x, large.y), large.z), max(max(far.x, far.y), far.z)) + 1e-7; }

Hit firstOn(float3 from, float3 way, float begin, float end, uint moment) {
    Hit o = { 1.0, 1.0, 1.0, 1e9, 0u, 0u, 0.0 };
    RayDesc r = rayOf(from, way, end);
    r.TMin = begin;
    RayQuery<RAY_FLAG_CULL_NON_OPAQUE> q;
    q.TraceRayInline(table()->scene, RAY_FLAG_NONE, moment, r);
    q.Proceed();
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return o;
    o.far = q.CommittedRayT(), o.draw = q.CommittedInstanceID(), o.triangle = q.CommittedPrimitiveIndex(), o.corner = q.CommittedTriangleBarycentrics(), o.placed = q.CommittedObjectToWorld3x4(), o.instance = q.CommittedInstanceIndex();
    const uint geometry = q.CommittedGeometryIndex();
    if (geometry != 0u) { uint* things = words() + g.frame->things; o.draw = things[things[3u * o.draw + 2u] + geometry - 1u]; }
    return o;
}

// ---- the light -----------------------------------------------------------------------------------------------------------

float3 skyAlong(float3 way) {
    if (g.frame->sky == 0u) return SHADED->step[0].env.rgb;
    const AroundLight c = *sky();
    return skyRadiance(way.z, c.overhead.rgb, c.horizon.rgb, c.ground.rgb);
}
float3 fillAbout(float3 normal) {
    if (g.frame->sky == 0u) return 0.0;
    const AroundLight c = *sky();
    return c.fill.rgb * max(1.0 + dot(c.lean.xyz, normal), 0.0);
}
uint2 lampsFor(uint draw) { return g.frame->lights != 0u ? lampsThatLight(words() + g.frame->lights, draw) : uint2(~0u); }
// A lamp as a way can meet it: one without a size is as large as the real sun, or as a thumb far off.
Lamp metAs(uint k, float3 from) {
    Lamp l = lamps()[k];
    if (l.kind == kLampDirectional) l.kind = kLampSun, l.size = 0.00465;
    if (l.kind == kLampSphere) l.size = max(l.size, 0.002 * length(l.at - from));
    return l;
}
#ifdef VIEW_DULL
// A lobe of slopes (GGX) as two normal ones: how wide the core and the skirt are, in its width, and the skirt's part.
static const float kCore = 1.0, kSkirt = 3.5, kPart = 0.4;
float errorSum(float x) { const float a = abs(x), t = 1.0 / (1.0 + a * (0.278393 + a * (0.230389 + a * (0.000972 + a * 0.078108)))); return sign(x) * (1.0 - t * t * t * t); }
// How much of a normal lobe about a way falls on a lamp, and how far off that is.
float lobeOnLamp(Lamp l, float3 at, float3 way, float foot, float wide, out float reach) {
    reach = 1e30;
    if (l.kind == kLampSun) {
        const float c = dot(way, l.at), r = l.size;
        return c <= 0.0 ? 0.0 : r * r / (r * r + 2.0 * wide * wide) * exp(-(1.0 - c * c) / (r * r + 2.0 * wide * wide));
    }
    if (l.kind == kLampSphere) {
        const float3 to = l.at - at;
        reach = dot(to, way);
        if (reach <= 0.0) return 0.0;
        const float3 off = way * reach - to;
        const float s = foot + wide * reach, r2 = l.size * l.size, all = r2 + 2.0 * s * s;
        return r2 / all * exp(-dot(off, off) / all);
    }
    const float3 across = cross(l.x, l.y);
    const float along = dot(way, across);
    if (abs(along) < 1e-3 * length(across) || !shinesTo(l, way)) return 0.0;
    reach = dot(l.at - at, across) / along;
    if (reach <= 0.0) return 0.0;
    const float3 q = at + way * reach - l.at;
    const float s = max(foot + wide * reach, 1e-6 * reach) * sqrt(2.0), x = length(l.x), y = length(l.y), u = dot(q, l.x) / x, v = dot(q, l.y) / y;
    return 0.25 * (errorSum((x - u) / s) + errorSum((x + u) / s)) * (errorSum((y - v) / s) + errorSum((y + v) / s));
}
float3 lampShines(Lamp l, float3 from) { return l.kind == kLampSun ? sunRadiance(l) : l.kind == kLampSphere ? ballFrom(l, from).radiance : l.light; }
#endif
// How much of a lamp's light comes to a place straight through the solids on its way, unbent: by what their faces let by and their
// bodies leave.
float3 straightThrough(float3 from, float3 way, float reach, uint moment) {
    float3 left = 1.0;
    float t = 0.0, before = 0.0;
    Held in = { kNone };
    [loop] for (uint k = 0; k < 12u; ++k) {
        const Hit h = firstOn(from, way, t, reach, moment);
        if (h.far >= 1e9) break;
        const uint which = solidOf(h.draw);
        if (which == ~0u) return 0.0;
        const Body b = g.bodies[which];
        const Face s = faceOf(b, h.triangle, h.corner, h.placed, -way);
        Held then = in;
        if (s.within) in = in.with(which, b.rank), then = in.without(which); else then = in.with(which, b.rank);
        const uint here = in.rules(), there = then.rules();
        if (here != kNobody) left *= exp(-g.bodies[here].absorbs * (h.far - before));
        if (here != there) {
            const float eta = (here == kNobody ? 1.0 : g.bodies[here].ior) / (there == kNobody ? 1.0 : g.bodies[there].ior);
            left *= 1.0 - mirroredShare(abs(dot(s.flat, way)), min(eta, 1.0 / eta));
        }
        in = then, before = h.far, t = h.far * 1.000002 + 1e-6;
    }
    return left;
}
// What a met thing sends on of the lamps' light, each asked by a ray where it brings a fiftieth of all.
float3 fromLamps(Met m, uint draw, uint moment) {
    const Lobe lobe = shapedLobe(m.s);
    const uint2 mine = lampsFor(draw);
    float whole = 0.0;
    for (uint k = 0; k < g.frame->lamps; ++k)
        if (hasLamp(mine, k)) { const LampLight one = lampLight<kLitLamps>(m.s, lobe, lamps()[k]); if (one.cosine > 0.0) whole += bright(one.total()); }
    float3 light = 0.0;
    for (uint k = 0; k < g.frame->lamps; ++k) {
        if (!hasLamp(mine, k)) continue;
        const LampLight one = lampLight<kLitLamps>(m.s, lobe, lamps()[k]);
        if (one.cosine <= 0.0) continue;
        const float3 all = one.total();
        if (bright(all) < 0.02 * whole) continue;
        if (lampPlace(g.frame->casts[k >> 2], k) == 0u) { light += all; continue; }
        const LampWay to = lampWay(lamps()[k], m.from, 0.5);
        if (dot(to.way, m.s.normal) <= 0.0) continue;
        const float under = dot(to.way, m.flat);
        light += all * straightThrough(m.from, under < 0.0 ? normalize(to.way - m.flat * under) : to.way, to.far * 0.9999, moment);
    }
    return light;
}

// ---- the view -------------------------------------------------------------------------------------------------------------

// Where a place is in the picture, in pixels, and how far along the camera's axis.
float3 inPicture(float3 at) {
    const SurfaceCamera v = *camera();
    const float3 to = at - v.origin, n = cross(v.across, v.down);
    if (v.perspective == 0.0) {
        const float depth = dot(to, n) / dot(v.ahead, n);
        const float3 aside = to - v.ahead * depth;
        return float3(dot(aside, v.across) / dot(v.across, v.across), dot(aside, v.down) / dot(v.down, v.down), depth);
    }
    const float depth = dot(to, n) / dot(v.ahead, n);
    const float3 aside = to / depth - v.ahead;
    return float3(dot(aside, v.across) / dot(v.across, v.across), dot(aside, v.down) / dot(v.down, v.down), depth);
}
bool inside(float2 p) { return all(p >= 0.0) && all(p < float2(size())); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csSeen(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= size())) return;
    const int2 p = int2(t.xy);
    const uint at = pixelOf(p);
    SeenAt o = {};
    float4 shows = 0.0;
    const Surfaces all = opaque();
    if (surfaceCount(all, p) != 0u) {
        const Surface f = surfaceAt(all, p, 0u);
        o.draw = drawOf(SHADED, f.triangle), o.normal = octahedral(f.flat, 16);
        Look d;
        bool leans, alone;
        float open;
        const Scattering s = scatteringOf(camera(), nullptr, f, p, d, leans, open, alone);
        if (f.lit) {
            o.z = f.depth;
            Lobe lobe = shapedLobe(s);
            const float3 matte = lobe.matte;
            lobe.matte = 1.0;
            const uint2 mine = lampsFor(o.draw);
            float3 lit = 0.0, whole = 0.0, glint = 0.0;
            for (uint k = 0; k < g.frame->lamps; ++k) {
                if (!hasLamp(mine, k)) continue;
                const LampLight one = lampLight<kLitLamps>(s, lobe, lamps()[k]);
                if (one.cosine <= 0.0) continue;
                const uint place = lampPlace(g.frame->casts[k >> 2], k);
                const float arrives = place == 0u ? 1.0 : lampArrives(table()->shares.part[(place - 1u) / 3u], table()->shares.room, place, p, f);
                whole += one.diffusePart(), lit += one.diffusePart() * arrives, glint += one.mirroredPart() * arrives;
            }
            float3 round, sheen;
            if (g.frame->sky != 0u) {
                const AroundLight c = *sky();
                const LitRound from = { table()->roundRest, table()->part, table()->a, table()->b, (table()->has & 1u) != 0u ? table()->roundRoom : 0u, 0u };
                Round about = allArrives(s.normal.z);
                if ((table()->has & 1u) != 0u) about = roundIn(from, p, f, leans, s.normal.z);
                const LitMirror mirror = { table()->mirrorRest, table()->mirror, table()->mirrorRoom };
                float4 asked = 0.0;
                if ((table()->has & 2u) != 0u) asked = mirrorIn(mirror, p, f);
                round = c.overhead.rgb * about.part.x + c.horizon.rgb * about.part.y + c.ground.rgb * about.part.z + fillAbout(s.normal) * about.part.w;
                sheen = allRound(sky(), s, lobe, about, asked) - round;
            } else {
                round = SHADED->step[0].env.rgb, sheen = evenLight(s, lobe, round).mirroredPart();
            }
            round *= open, sheen *= open;
            o.lamps = half3(min(lit, 6e4)), o.round = half3(min(round, 6e4)), o.share = half(bright(whole) > 0.0 ? saturate(bright(lit) / bright(whole)) : 0.0);
            shows = float4(s.emitted + matte * (lit + round) + glint + max(sheen, 0.0), 1.0);
        } else {
            shows = float4(toLight(d.base.rgb), 1.0);
        }
    }
    g.seen[at] = o;
#ifdef VIEW_DULL
    const uint2 kept = packHalf4(min(shows, 6e4));
    g.soft[2u * at] = kept.x, g.soft[2u * at + 1u] = kept.y;
#endif
}
uint2 packHalf4(float4 v) { const uint4 h = f32tof16(v); return uint2(h.x | h.y << 16, h.z | h.w << 16); }
float4 unpackHalf4(uint2 w) { return float4(f16tof32(w.x & 0xffffu), f16tof32(w.x >> 16), f16tof32(w.y & 0xffffu), f16tof32(w.y >> 16)); }

#ifdef VIEW_DULL
static const uint kLevels = 8u;
uint2 levelSize(uint l) { return l == 0u ? size() : (size() >> l) + 1u; }
uint levelAt(uint l) { uint at = 0u; [loop] for (uint k = 0; k < l; ++k) { const uint2 n = levelSize(k); at += n.x * n.y; } return at; }
float4 cellOf(uint l, uint from, int2 x) {
    const int2 n = int2(levelSize(l));
    x = clamp(x, int2(0), n - 1);
    const uint at = 2u * (from + uint(x.y * n.x + x.x));
    return unpackHalf4(uint2(g.soft[at], g.soft[at + 1u]));
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csSofter(uint3 t : SV_DispatchThreadID) {
    const uint2 n = levelSize(g.pass);
    if (any(t.xy >= n)) return;
    const uint from = levelAt(g.pass - 1u);
    float4 sum = 0.0;
    [ForceUnroll] for (int y = 0; y < 2; ++y) [ForceUnroll] for (int x = 0; x < 2; ++x) {
        // What lies past the picture's edge shows nothing.
        const int2 q = int2(t.xy) * 2 + int2(x, y);
        if (all(q < int2(levelSize(g.pass - 1u)))) sum += 0.25 * cellOf(g.pass - 1u, from, q);
    }
    const uint at = 2u * (levelAt(g.pass) + t.y * n.x + t.x);
    const uint2 kept = packHalf4(sum);
    g.soft[at] = kept.x, g.soft[at + 1u] = kept.y;
}
// The view's light about a place, as a normal lobe of `r` pixels sees it; w: how much of that the view shows.
float4 softly(float2 q, float r) {
    const float l = clamp(log2(max(r, 0.5) / 0.5), 0.0, float(kLevels - 1u));
    const uint low = uint(l);
    float4 o = 0.0;
    [ForceUnroll] for (uint k = 0; k < 2u; ++k) {
        const uint at = min(low + k, kLevels - 1u), from = levelAt(at);
        const float2 c = q / float(1u << at) - 0.5, f = frac(c);
        const int2 x = int2(floor(c));
        o += lerp(lerp(cellOf(at, from, x), cellOf(at, from, x + int2(1, 0)), f.x), lerp(cellOf(at, from, x + int2(0, 1)), cellOf(at, from, x + int2(1, 1)), f.x), f.y) * (k == 0u ? 1.0 - frac(l) : frac(l));
    }
    return o;
}
#else
[shader("compute")]
[numthreads(8, 8, 1)]
void csSofter() {}
#endif

// ---- a solid's fill ------------------------------------------------------------------------------------------------------

static const uint kFillThreads = 64u, kFillEach = 4u;
groupshared float4 gWay[kFillThreads * kFillEach];   // the way, and whether it counts
groupshared float3 gCame[kFillThreads * kFillEach];
[shader("compute")]
[numthreads(kFillThreads, 1, 1)]
void csFill(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    const uint which = group.x;
    if (which >= g.frame->count) return;
    const Solid s = ((Solid*)(words() + g.frame->solids))[which];
    const Body b = g.bodies[which];
    const Placed place = placeOf(chunkOf(SHADED, (words() + g.frame->things)[3u * s.draw]));
    const float3x4 placed = float3x4(place.x.x, place.y.x, place.z.x, place.at.x, place.x.y, place.y.y, place.z.y, place.at.y, place.x.z, place.y.z, place.z.z, place.at.z);
    [loop] for (uint k = 0; k < kFillEach; ++k) {
        const uint n = thread * kFillEach + k;
        uint seed = mixed(n + 1u);
        const uint triangle = min(uint(unit(seed) * float(s.triangles)), s.triangles - 1u);
        float2 u = float2(unit(seed = mixed(seed)), unit(seed = mixed(seed)));
        if (u.x + u.y > 1.0) u = 1.0 - u;
        Face f = faceOf(b, triangle, u, placed, 0.0);  // 0: as it is
        // The ways lie evenly in all, half of them outwards.
        const float z = (float(n) + 0.5) / float(kFillThreads * kFillEach), turn = 2.39996323 * float(n), side = sqrt(1.0 - z * z);
        const float3 way = normalize(mul(float3(side * cos(turn), side * sin(turn), z), axesAbout(f.flat)));
        const float3 from = f.at + f.flat * (2.0 * slack(f.at));
        const Hit h = firstOn(from, way, 0.0, 1e6, g.frame->moment);
        float3 light = skyAlong(way);
        if (h.far < 1e9) {
            if (solidOf(h.draw) != ~0u) light = -1.0;  // the next one's to say
            else {
                const Met m = metAt(h, from, way, 0.0);
                if (m.shown) light = toLight(m.colour);
                else {
                    // What it gets from all round, by one ray.
                    const Lobe lobe = lobeOf(m.s);
                    const float2 of = float2(unit(seed = mixed(seed)), unit(seed = mixed(seed)));
                    const float r = sqrt(of.x), a = 6.28318531 * of.y;
                    float3 to = normalize(mul(float3(r * cos(a), r * sin(a), sqrt(max(1.0 - of.x, 1e-6))), axesAbout(m.s.normal)));
                    to -= m.flat * min(dot(to, m.flat), 0.0);
                    const bool open = firstOn(m.from, normalize(to), 0.0, 1e6, g.frame->moment).far >= 1e9;
                    light = m.s.emitted + fromLamps(m, h.draw, g.frame->moment) + (lobe.matte + lobe.reflected * lobe.bounces) * (1.0 - m.shut) * ((open ? skyAlong(to) : float3(0.0)) + fillAbout(m.s.normal));
                }
            }
        }
        const bool counts = light.r >= 0.0 && all(light < 1e9);
        gWay[n] = float4(way, counts ? 1.0 : 0.0), gCame[n] = counts ? light : 0.0;
    }
    GroupMemoryBarrierWithGroupSync();
    if (thread != 0u) return;
    // The least squares of a + b . d, held to a little where the ways that count leave a direction open.
    float4 rows[4] = { float4(1e-3, 0, 0, 0), float4(0, 2.0, 0, 0), float4(0, 0, 2.0, 0), float4(0, 0, 0, 2.0) };
    float3 to[4] = { 0.0, 0.0, 0.0, 0.0 };
    [loop] for (uint n = 0; n < kFillThreads * kFillEach; ++n) {
        const float4 w = float4(1.0, gWay[n].xyz);
        if (gWay[n].w == 0.0) continue;
        [ForceUnroll] for (uint i = 0; i < 4u; ++i) rows[i] += w[i] * w, to[i] += w[i] * gCame[n];
    }
    [ForceUnroll] for (uint i = 0; i < 4u; ++i) {
        const float by = 1.0 / rows[i][i];
        rows[i] *= by, to[i] *= by;
        [ForceUnroll] for (uint j = 0; j < 4u; ++j) if (j != i) { const float of = rows[j][i]; rows[j] -= of * rows[i], to[j] -= of * to[i]; }
    }
    [ForceUnroll] for (uint i = 0; i < 4u; ++i) g.fills[4u * which + i] = float4(to[i], 0.0);
}
float3 fillAlong(uint which, float3 way) {
    float4* f = g.fills + 4u * which;
    return max(f[0].rgb + f[1].rgb * way.x + f[2].rgb * way.y + f[3].rgb * way.z, 0.0);
}

// ---- the lists --------------------------------------------------------------------------------------------------------------
// An entry: the pixel, from the 24th bit on which of its surfaces, from the 26th on 0 for that surface's own place or one more than the sample's.

uint listed(uint entry, bool want) {  // its place there; past the list's end it is counted alone
    const uint n = WaveActiveCountBits(want), before = WavePrefixCountBits(want);
    uint from = 0u;
    if (n == 0u) return ~0u;
    if (WaveIsFirstLane()) InterlockedAdd(g.lists[g.pass], n, from);
    from = WaveReadLaneFirst(from) + before;
    const bool fits = want && from < (g.pass == 0u ? g.frame->pixels : g.frame->listed);
    if (fits) g.lists[kHead + (g.pass == 0u ? 0u : g.frame->pixels) + from] = entry;
    return fits ? from : ~0u;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFirst(uint3 t : SV_DispatchThreadID) {
    const bool in = all(t.xy < size());
    const uint at = in ? pixelOf(int2(t.xy)) : 0u;
    const uint slot = listed(at, in && surfaceCount(fronts(), int2(t.xy)) != 0u);
    if (!in) return;
    g.ends[2u * at] = 0u, g.ends[2u * at + 1u] = slot;
    if (slot != ~0u) [ForceUnroll] for (uint k = 0; k < kSums; ++k) { const uint s = sumAt(k, slot); g.sums[s] = g.sums[s + 1u] = g.sums[s + 2u] = 0u; }
}
static const uint kAgain = 1u;  // of `ends`: the pixel asks at more places
[shader("compute")]
[numthreads(8, 8, 1)]
void csAgain(uint3 t : SV_DispatchThreadID) {
    const int2 p = int2(t.xy);
    uint own = 0u, at = 0u, count = 0u, samples = 0u;
    bool again = false;
    if (all(t.xy < size())) {
        at = pixelOf(p), own = g.ends[2u * at] & ~kAgain;
        if (own != 0u) {
            count = surfaceCount(fronts(), p), samples = surfaceAt(fronts(), p, 0u).samples;
            again = g.frame->all != 0u;
            [loop] for (uint k = 0; k < 8u && !again; ++k) {
                const int2 q = p + int2[8](int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1), int2(1, 1), int2(-1, -1), int2(1, -1), int2(-1, 1))[k];
                if (all(q >= 0) && all(q < int2(size()))) again = (g.ends[2u * pixelOf(q)] & ~kAgain) != own;
            }
            again = again && countbits(samples) > 1u;
            if (again) InterlockedOr(g.ends[2u * at], kAgain);
        }
    }
    [loop] for (uint s = 0; s < 4u; ++s) {  // the first and the last of the samples that it covers, or all
        const bool asked = again && (samples >> s & 1u) != 0u && (g.frame->more == 4u || s == uint(firstbitlow(samples)) || s == uint(firstbithigh(samples)));
        listed(at | (s + 1u) << 26, asked);
    }
    [loop] for (uint k = 1u; k < 4u; ++k) {
        bool some = k < count;
        if (some) {
            const uint index = table()->frontMore.Load(int3(p, 0)) + k - 1u, to = sumOfOther(index);
            InterlockedMax(g.lists[kRestCount], index + 1u);
            some = index < g.frame->room;
            if (some) g.sums[to] = g.sums[to + 1u] = g.sums[to + 2u] = 0u;
        }
        listed(at | k << 24, some);
    }
}
// The dispatches for what was counted.
static const uint kThreads = 32u, kRow = 32768u;
[shader("compute")]
[numthreads(1, 1, 1)]
void csGroups() {
    const uint most = g.pass == 0u ? g.frame->pixels : g.pass == 1u ? g.frame->listed : g.frame->missed;
    const uint n = (min(g.lists[g.pass], most) + kThreads - 1u) / kThreads;
    g.groups[4u * g.pass] = min(n, kRow), g.groups[4u * g.pass + 1u] = (n + kRow - 1u) / kRow, g.groups[4u * g.pass + 2u] = 1u;
    if (g.pass == 2u) g.lists[kRooms] = g.frame->pixels, g.lists[kRooms + 1u] = g.frame->listed, g.lists[kRooms + 2u] = g.frame->missed, g.lists[kRooms + 3u] = g.frame->room;
}

// ---- the ways ---------------------------------------------------------------------------------------------------------------

struct Going {
    float3 from; uint in_;
    float3 way; uint seen;     // a number for all that it has gone through
    float3 through; uint tree; // the turns taken since the first face, a bit each; kFor: one that is followed for the neighbours too
#ifdef VIEW_DULL
    float foot, wide;          // how far about the way its light is gathered here, and how fast that grows
#endif
};
static const uint kFor = 1u << 31, kAsked = 1u << 30;  // kAsked, in in_: the lamps on this way have been asked for
static const uint kStack = 5u;
struct Walk {
    Going q[kStack];
    uint n, to, toShared, done, budget, body;
    uint passed, last, seen, tree, phase, phases;  // passed, last: the lamps that it met, and what its strongest way ended on
    float least, shared, main;
#ifdef VIEW_DULL
    float foot, wide;
#endif
    float3 light, side;        // side: what the ways that are shared brought
    [mutating] void add(float3 l) { if ((tree & kFor) != 0u) side += l; else light += l; }
    float3 fill(float3 way) { return fillAlong(body, way); }
    [mutating] void push(float3 at, float3 flat, float3 way, float3 through, uint in_, uint tree_) {
        if (shared > 0.0 && (tree_ & kFor) == 0u && tree_ >= 4u && bright(through) < shared) {
            if ((mixed(tree_) >> 7 & phases) != phase) return;
            tree_ |= kFor;
        }
        uint k = n;
        if (n >= kStack) {  // full: the weakest of all gives way
            float weakest = bright(through);
            [loop] for (uint m = 0; m < kStack; ++m) { const float l = bright(q[m].through); if (l < weakest) weakest = l, k = m; }
            const float3 l = k == n ? through * fill(way) : q[k].through * fill(q[k].way);
            if (((k == n ? tree_ : q[k].tree) & kFor) != 0u) side += l; else light += l;
            if (k == n) return;
        } else ++n;
        q[k].from = at + flat * ((dot(way, flat) >= 0.0 ? 1.0 : -1.0) * slack(at)), q[k].way = way, q[k].through = through, q[k].in_ = in_, q[k].seen = seen, q[k].tree = tree_;
#ifdef VIEW_DULL
        q[k].foot = foot, q[k].wide = wide;
#endif
    }
    [mutating] void met(Face s, uint which, float3 v, uint in_, float3 through, bool first) {
        const Body r = g.bodies[which];
        const Held held = { in_ & kNone };
        Held here = held, then = held;
        if (s.within) here = held.with(which, r.rank), then = here.without(which); else then = held.with(which, r.rank);
        const uint a_ = here.rules(), b_ = then.rules();
        if (a_ == b_) { push(s.at, s.flat, -v, through, then.w, tree); return; }
        const float eta = (a_ == kNobody ? 1.0 : a_ == which ? r.ior : g.bodies[a_].ior) / (b_ == kNobody ? 1.0 : b_ == which ? r.ior : g.bodies[b_].ior);
        float3 h = s.n;
#ifdef VIEW_DULL
        // Four ways over a dull first face's lobe, on a ring of slopes; each of four neighbours follows one, for all of them.
        static const float kRing = 0.9, kRest = 0.6;
        const bool ring = first && r.width > 0.0 && shared > 0.0;
        if (ring) {
            const float3x3 o = axesAbout(s.n);
            const uint of = phases == 3u ? phase : phase * 3u;
            const float2 q = float2((of & 1u) != 0u ? 1.0 : -1.0, (of >> 1) != 0u ? 1.0 : -1.0) * (0.7071 * kRing * r.width);
            h = normalize(s.n + o[0] * q.x + o[1] * q.y);
            if (dot(h, v) < 0.02) h = s.n;
            through *= 1.0 / float(phases + 1u), tree |= kFor, passed += mixed(which + 3u);
        }
        const float width = ring ? kRest * r.width : r.width;
#endif
        const Turns w = turnsAt(s.flat, v, eta, h);
        const float3 a = through * w.share, b = through * (1.0 - w.share);
        const float la = bright(a), lb = bright(b);
        const uint before = mixed(seen + mixed(which * 2u + uint(s.within) + s.facet));
#ifdef VIEW_DULL
        const float before_ = wide;
        wide = sqrt(before_ * before_ + 4.0 * width * width);
#endif
        seen = mixed(before + 1u);
        if (first || la > least) push(s.at, s.flat, w.back, a, in_, (tree & kFor) | (tree << 1 & 0x3fffffffu)); else add(a * fill(w.back));
#ifdef VIEW_DULL
        // A slope of the face turns what goes through by 1 - eta of itself, and what came in spread out leaves spread by eta.
        const float turn = abs(1.0 - eta) * width;
        wide = sqrt(before_ * before_ * eta * eta + turn * turn);
#endif
        seen = mixed(before);
        if (first || lb > least) push(s.at, s.flat, w.on, b, then.w, (tree & kFor) | (tree << 1 & 0x3fffffffu) | 1u); else if (lb > 0.0) add(b * fill(w.on));
    }
    [mutating] void begins(uint entry, uint slot) {
        const uint pixel = entry & 0xffffffu, k = entry >> 24 & 3u, place = entry >> 26;
        const int2 p = int2(pixel % size().x, pixel / size().x);
        const Surface f = surfaceAt(fronts(), p, k);
        const Chunk chunk = chunkOf(SHADED, f.triangle);
        body = solidOf(chunk.draw);
        n = 0u, done = 0u, light = side = 0.0, passed = last = seen = 0u, main = 0.0, tree = 1u;
#ifdef VIEW_DULL
        foot = wide = 0.0;
#endif
        const bool own = g.pass == 0u;
        budget = own ? g.frame->faces : g.frame->places, least = own ? g.frame->least : g.frame->leastThere, shared = k == 0u ? g.frame->shared : 0.0;
        to = k != 0u ? sumOfOther(f.index) : sumAt(own ? kOwn : kOthers, slot), toShared = sumAt(own ? kShared : kSharedOthers, slot);
        phases = own || g.frame->more == 4u ? 3u : 1u;
        phase = own ? uint(p.x & 1) | uint(p.y & 1) << 1 : g.frame->more == 4u ? place - 1u : uint(place - 1u != uint(firstbitlow(f.samples)));
        // Where the pixel's line of sight meets the triangle's plane.
        const Placed stands = placeOf(chunk);
        const Corners c = cornersOf(f.triangle, chunk, stands);
        const float3 w = c.shares(float2(p) + (place == 0u ? f.place : kSurfaceSamples[place - 1u]), pictureSize()), held = max(w, 0.0) / max(dot(max(w, 0.0), 1.0), 1e-6);
        const uint3 na = uint3(words3Bits(c.vertices + 6u * c.at.x + 3u)), nb = uint3(words3Bits(c.vertices + 6u * c.at.y + 3u)), nc = uint3(words3Bits(c.vertices + 6u * c.at.z + 3u));
        Face s;
        s.at = stands.point(c.point(w)), s.flat = normalize(cross(stands.way(c.pb - c.pa), stands.way(c.pc - c.pa)) * stands.side), s.n = normalize(stands.normal(c.normal(held)));
        s.facet = all(na == nb) && all(nb == nc) ? mixed(octahedral(s.flat, 16) & 0xfff8fff8u) : 0u;
        const SurfaceCamera eye = *camera();
        const float3 v = eye.perspective != 0.0 ? normalize(eye.origin - s.at) : -normalize(eye.ahead);
        if (dot(s.flat, v) < 0.0) s.flat = -s.flat, s.n = -s.n;
        s.within = false;
        met(s, body, v, kNone, 1.0, true);
    }
    // One ray. false: nothing is left.
    [mutating] bool step() {
        if (n == 0u) return false;
        uint best = 0u;
        float most = bright(q[0].through);
        if (done > 0u) [loop] for (uint m = 1u; m < n; ++m) { const float l = bright(q[m].through); if (l > most) most = l, best = m; }
        Going b = q[best];
        q[best] = q[--n];
        if (done++ >= budget) {
            tree = b.tree, add(b.through * fill(b.way));
            [loop] for (uint m = 0; m < n; ++m) tree = q[m].tree, add(q[m].through * fill(q[m].way));
            n = 0u;
            return false;
        }
        seen = b.seen, tree = b.tree;
        const bool mine = (tree & kFor) == 0u;
        const float strength = mine ? most : 0.0;
        const uint inner = b.in_ & 1023u;
        const bool asked = (b.in_ & kAsked) != 0u;
        b.in_ &= ~kAsked;
        const Hit x = firstOn(b.from, b.way, 0.0, 1e6, g.frame->moment);
        const bool some = x.far < 1e9;
        const float far = some ? x.far : 1e6;
        if (some && inner != kNobody) b.through *= exp(-g.bodies[inner].absorbs * x.far);
#ifdef VIEW_DULL
        foot = b.foot, wide = b.wide;
        const bool dull = wide > 0.0;
#else
        const bool dull = false;
#endif
        if (inner == kNobody && !asked) {
            const uint2 lit = lampsFor(g.bodies[body].draw);
            for (uint k = 0; k < g.frame->lamps; ++k) {
                if (!hasLamp(lit, k)) continue;
                const Lamp l = metAs(k, b.from);
#ifdef VIEW_DULL
                if (dull) {
                    float reach;
                    const float on = lerp(lobeOnLamp(l, b.from, b.way, foot * kCore, wide * kCore, reach), lobeOnLamp(l, b.from, b.way, foot * kSkirt, wide * kSkirt, reach), kPart);
                    if (on > 0.0 && reach <= far) add(b.through * on * lampShines(l, b.from));
                    continue;
                }
#endif
                LampWay to;
                if (!lampAlong(l, b.from, b.way, to) || to.far > far) continue;
                const float3 got = b.through * to.radiance;
                add(got);
                if (mine && bright(got) > 0.02) passed += mixed(seen + 77u + k);
            }
        }
#ifdef VIEW_DULL
        foot += wide * min(far, 1e4);
#endif
        if (!some) {
            if (strength > main) main = strength, last = mixed(seen + 5u);
            add(b.through * skyAlong(b.way));
            return n > 0u;
        }
        const uint which = solidOf(x.draw);
        if (which != ~0u) {
            met(faceOf(g.bodies[which], x.triangle, x.corner, x.placed, -b.way), which, -b.way, b.in_, b.through, false);
            return n > 0u;
        }
        const Met m = metAt(x, b.from, b.way, dull ? 0.0 : 0.001 * x.far);
        if (m.shown) {
            if (strength > main) main = strength, last = mixed(seen + mixed(x.draw + 9u));
            add(b.through * toLight(m.colour));
            return n > 0u;
        }
        const float3 place = inPicture(m.s.position);
#ifdef VIEW_DULL
        if (dull) {
            const SurfaceCamera eye = *camera();
            const float pixel = eye.perspective != 0.0 ? eye.pixel * place.z : eye.pixel, r = foot / max(pixel, 1e-9);
            if (r > 0.7) {
                if (strength > main) main = strength, last = mixed(seen + 9u);  // what lies behind is soft: its edges are none of the pixel's
                float4 v = 0.0;
                if (place.z > g.frame->near && all(place.xy > -r) && all(place.xy < float2(size()) + r)) v = lerp(softly(place.xy, r * kCore), softly(place.xy, r * kSkirt), kPart);
                add(b.through * (v.w > 0.3 ? v.rgb / v.w : m.s.emitted + fill(b.way)));
                return n > 0u;
            }
        }
#endif
        if (strength > main) main = strength, last = mixed(seen + mixed(x.draw + 9u));
        Lobe lobe = lobeOf(m.s);
        const float glint = dot(lobe.reflected * lobe.bounces, float3(1)), mattes = dot(lobe.matte, float3(1));
        // A thing that mostly mirrors: the way goes on from it. Its lamps are asked below by the closed form.
        const bool metal = glint > mattes;
        add(b.through * m.s.emitted);
        if (metal) {
#ifdef VIEW_DULL
            if (m.s.width > kPolished) wide = sqrt(wide * wide + 4.0 * m.s.width * m.s.width);
#endif
            push(m.s.position, m.flat, reflectFrom(b.way, m.s.normal, m.flat), b.through * lobe.reflected * lobe.bounces, b.in_ | kAsked, tree);
        }
        if (place.z > g.frame->near && inside(place.xy)) {
            const float2 c = place.xy - 0.5, f = frac(c);
            const int2 low = int2(floor(c));
            float3 arrives = 0.0, round = 0.0;
            float share = 0.0, sum = 0.0;
            [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
                const int2 o = clamp(low + int2(int(k & 1u), int(k >> 1)), int2(0), int2(size()) - 1);
                const SeenAt w = g.seen[pixelOf(o)];
                if (w.z == 0.0 || w.draw != x.draw || abs(w.z - place.z) > 0.01 * place.z || dot(fromOctahedral(w.normal, 16), m.flat) < 0.6) continue;
                const float by = ((k & 1u) != 0u ? f.x : 1.0 - f.x) * ((k >> 1) != 0u ? f.y : 1.0 - f.y) + 1e-4;
                arrives += float3(w.lamps) * by, round += float3(w.round) * by, share += float(w.share) * by, sum += by;
            }
            if (sum > 0.2) {
                add(b.through * ((arrives + round) * lobe.matte + (metal ? float3(0.0) : round * lobe.reflected * lobe.bounces)) / sum);
                if (m.s.width < 0.5 && share > 0.0) {
                    lobe = shapedLobe(m.s);
                    const uint2 lit = lampsFor(x.draw);
                    for (uint k = 0; k < g.frame->lamps; ++k) {
                        if (!hasLamp(lit, k)) continue;
                        const LampLight one = lampLight<kLitLamps>(m.s, lobe, lamps()[k]);
                        if (one.cosine > 0.0) add(b.through * one.mirroredPart() * (share / sum));
                    }
                }
                return n > 0u;
            }
        }
        uint at;
        InterlockedAdd(g.lists[kMissedCount], 1u, at);
        if (at < g.frame->missed) {
            Missed o;
            o.to = mine ? to : toShared, o.through = half3(min(b.through, 6e4)), o.body = uint16_t(body), o.from = b.from, o.far = x.far, o.way = b.way;
            g.missed[at] = o;
        }
        return n > 0u;
    }
};
uint3 words3Bits(uint* at) { return uint3(at[0], at[1], at[2]); }
float3 reflectFrom(float3 way, float3 normal, float3 flat) {
    const float3 to = way - 2.0 * dot(way, normal) * normal;
    const float under = dot(to, flat);
    return under <= 0.0 ? normalize(to - flat * (under - 1e-3)) : to;
}
[shader("compute")]
[numthreads(kThreads, 1, 1)]
void csFollow(uint3 t : SV_DispatchThreadID) {
    const uint at = t.y * kRow * kThreads + t.x, most = g.pass == 0u ? g.frame->pixels : g.frame->listed;
    if (at >= min(g.lists[g.pass], most)) return;
    const uint entry = g.lists[kHead + (g.pass == 0u ? 0u : g.frame->pixels) + at], pixel = entry & 0xffffffu;
    Walk w;
    w.begins(entry, g.pass == 0u ? at : g.ends[2u * pixel + 1u]);
    [loop] for (uint turn = 0; turn < 80u && w.step(); ++turn) {}  // a fixed end, whatever the budget says
    addTo(w.to, w.light), addTo(w.toShared, w.side);
    if (g.pass == 0u) g.ends[2u * pixel] = ((w.passed + w.last) & ~kAgain) | 2u;
}
// Of an end that the view doesn't show the lamps are asked by rays, and what comes from all round is the solid's fill.
[shader("compute")]
[numthreads(kThreads, 1, 1)]
void csMissed(uint3 t : SV_DispatchThreadID) {
    const uint at = t.y * kRow * kThreads + t.x;
    if (at >= min(g.lists[kMissedCount], g.frame->missed)) return;
    const Missed o = g.missed[at];
    const Hit h = firstOn(o.from, o.way, o.far * 0.999, 1e6, g.frame->moment);  // again: what it is of takes more room than another short ray takes time
    if (h.far >= 1e9) return;
    const Met m = metAt(h, o.from, o.way, 0.0);
    const Lobe lobe = lobeOf(m.s);
    const bool metal = dot(lobe.reflected * lobe.bounces, float3(1)) > dot(lobe.matte, float3(1));
    float4* f = g.fills + 4u * uint(o.body);
    const float3 n = m.s.normal, mirror = reflectFrom(o.way, n, m.flat);
    float3 light = max(f[0].rgb + (f[1].rgb * n.x + f[2].rgb * n.y + f[3].rgb * n.z) * (2.0 / 3.0), 0.0) * lobe.matte;
    if (!metal) light += fillAlong(o.body, mirror) * lobe.reflected * lobe.bounces;  // a metal's way goes on by itself
    addTo(o.to, (light * (1.0 - m.shut) + fromLamps(m, h.draw, g.frame->moment)) * float3(o.through));
}

// ---- the whole ----------------------------------------------------------------------------------------------------------------
// What the neighbours followed for a pixel: each of the four kinds of ways from the nearest pixels that follow it. One that found a
// lamp alone counts for less among several.
float3 neighbours(int2 p) {
    float3 sum[4] = { 0.0, 0.0, 0.0, 0.0 };
    float n[4] = { 0.0, 0.0, 0.0, 0.0 };
    [ForceUnroll] for (int y = -2; y <= 2; ++y) [ForceUnroll] for (int x = -2; x <= 2; ++x) {
        const int2 q = p + int2(x, y);
        if (any(q < 0) || any(q >= int2(size()))) continue;
        const uint at = pixelOf(q);
        if (g.ends[2u * at] == 0u) continue;
        const uint k = uint(x & 1) | uint(y & 1) << 1;
        const float3 v = sumIn(sumAt(kShared, g.ends[2u * at + 1u]));
        const float w = float((3 - abs(x)) * (3 - abs(y))) / (1.0 + 4.0 * bright(v));
        sum[k] += v * w, n[k] += w;
    }
    float3 all = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) all += sum[k] / max(n[k], 1e-6);
    return all;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csJoin(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= size())) return;
    const int2 p = int2(t.xy);
    const uint at = pixelOf(p), ends = g.ends[2u * at], slot = g.ends[2u * at + 1u];
    float3 light = 0.0;
    if (ends != 0u) {
        light = sumIn(sumAt(kOwn, slot)) + neighbours(p);
        const uint samples = surfaceAt(fronts(), p, 0u).samples;
        if ((ends & kAgain) != 0u) {
            const float3 others = sumIn(sumAt(kOthers, slot)), shared = sumIn(sumAt(kSharedOthers, slot));
            if (g.frame->more == 4u) light = (others + 4.0 * shared) / float(countbits(samples));
            else light = 0.5 * light + 0.25 * others + 0.5 * shared;
        }
        const uint count = surfaceCount(fronts(), p);
        [loop] for (uint k = 1u; k < count; ++k) {
            const uint index = table()->frontMore.Load(int3(p, 0)) + k - 1u;
            if (index < g.frame->room) table()->rest[index] = packHalf4(float4(min(sumIn(sumOfOther(index)), 6e4), 1.0));
        }
    }
    table()->light.Store(t.xy, float4(min(light, 6e4), ends != 0u ? 1.0 : 0.0));
    table()->near.Store(t.xy, 0.0);
}
