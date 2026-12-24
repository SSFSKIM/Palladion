//! targets spirv
// What a view's polished surfaces mirror, by rays along their lobes: how much of the light from all round arrives, where the
// eight numbers that the sky's node says of a place (sky/parts.slang's Opens) can't tell, since the lobe is narrower than
// those hold; and what the things that stand in its way send (cpp/render/sky/mirror.h says what goes in and comes out). The
// rays are GGX's visible normals'. What they find open is a share of what the same rays would find were nothing in the way:
// with nothing there the light is the closed form's, exactly.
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

// In stream memory; mirror.cpp's MirrorFrame. After it, at places told in words from its beginning: the SurfaceCamera with
// the lamps, the AroundLight and the lobes' table as lit_step::put leaves them; view3d::Takes, where something is
// translucent; and what a hit is of.
struct MirrorFrame {
    uint first, own;   // rays of a surface, and of one that is listed
    uint steps;        // how many things after another are followed; 0: what stands in the way is black
    uint mask;         // the shutter's moments that the view shows
    uint room;         // records of the pixels' other surfaces
    uint list;         // surfaces that may be listed
    float reach;       // metres: what stands further off takes nothing of a fill
    uint lit;          // SurfaceCamera and what follows it,
    uint lamps, kinds; // how many of them, and Lit's
    uint casts;        // LampShares::where
    uint takes;        // Takes; 0: nothing is translucent
    uint things;       // two words a draw: the number of its first triangle (shade.slang), and where, from here, the draws of a
                       // structure that begins with it are, the second first
    uint pad0, pad1, pad2;
};
// What a pass reads by address and handle, one row a pass; mirror.cpp's MirrorTable.
struct MirrorTable {
    uint4* others;       // Surfaces::rest
    uint2* rest;         // the product's three
    uint2* restSent;
    uint4* roundRest;    // what the sky's node says: LitRound's
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> part, a, b;
    DescriptorHandle<WTexture2D<float4>> light;
    DescriptorHandle<WTexture2D<float4>> sent;
    CastScene scene;     // all that is in the light's way
    CastScene casters;   // what throws a lamp's shadow, opaque,
    CastScene veils;     // and what does and is not
    uint roundRoom;      // records of roundRest
    uint has;            // 1: `casters`, 2: `veils`
};
struct Mirror {
    MirrorFrame* frame;
    Shaded* shaded;
    uint* own;           // the list's dispatch, and the counts below; then the surfaces, two words each
    uint2* state;        // by pixel, then by Surface::index: what csFirst found
    uint64_t table;      // MirrorTable
};
[[vk::push_constant]] ConstantBuffer<Mirror> g;
static MirrorTable t;    // each entry point reads it

uint* words() { return (uint*)g.frame; }
SurfaceCamera* camera() { return (SurfaceCamera*)(words() + g.frame->lit); }
Lamp* lamps() { return (Lamp*)(camera() + 1); }
AroundLight* sky() { return (AroundLight*)(lamps() + g.frame->lamps); }
LobeTableAt lobes() {
    LobeTableAt o = { (uint4*)(sky() + 1) };
    return o;
}

static const uint kOwnHead = 16u;  // words
static const uint kCount = 4u, kRest = 5u, kGiven = 6u, kAsked = 8u;

uint2 size() { return uint2(camera()->width, camera()->height); }
uint stateAt(uint2 p, uint index) { return index == kFirstSurface ? p.y * size().x + p.x : size().x * size().y + index; }

// ---- who asks -----------------------------------------------------------------------------------------------------

// From the first width of a lobe (GGX's alpha) on what the eight numbers say comes in, and at the second it is all there is;
// and the share of an even light that is mirrored: under the first it is not seen, from the second on it counts in full.
static const float kNarrow = .15, kWide = .3, kLittle = .08, kMuch = .2;
float polished(Scattering s, Lobe lobe) {
    const float mirrors = dot(lobe.reflected * lobe.bounces, float3(1)), share = mirrors / max(mirrors + dot(lobe.matte, float3(1)), 1e-6);
    return (1.0 - smoothstep(kNarrow, kWide, s.width)) * smoothstep(kLittle, kMuch, share);
}

struct Asking {
    float weight;     // of what the rays say; 0: it asks for nothing
    float4 told;      // what is known without them, as the product has it
    Scattering s;
    float matte;      // its other light, about: what the noise of the mirrored part is seen beside
    float3 flat;
    float3 at, across, down;  // where the rays begin: on the surface, off itself; and over which part of the pixel
};
Asking askingOf(uint2 p, Surface f) {
    Asking o = (Asking)0;
    if (!f.lit) return o;
    DrawRec d = SHADED->draws[drawOf(SHADED, f.triangle)];
    if (!hasImages(d) && d.emission.w * d.emission.w >= kWide) return o;
    const LitRound at = { t.roundRest, t.part, t.a, t.b, t.roundRoom, 0u };
    Round round = roundIn(at, int2(p), f, false, 0.0);
    if (allOpen(round) && round.part.w >= .997) return o;
    const Scattering s = scatteringOf(camera(), f, int2(p), d);
    const Lobe lobe = lobeOf(s);
    o.weight = polished(s, lobe);
    if (o.weight <= 0.0) return o;
    if (leansBy(d)) round.part = leantSky(round.part, f.normal.z, s.normal.z);
    const AroundLight c = *sky();
    o.matte = dot(lobe.matte * (c.overhead.rgb * round.part.x + c.horizon.rgb * round.part.y + c.ground.rgb * round.part.z + c.fill.rgb * round.part.w), float3(1.0 / 3.0));
    o.told = float4(lobeOpen(s, round), round.part.w);
    o.s = s, o.flat = f.flat;
    // A ray begins off its surface by eight of the last bits that the place is told in, and a tenth of a pixel, as the
    // sky's do (sky/around.slang).
    const SurfaceCamera v = *camera();
    const float2 px = float2(p) + f.place;
    const float3 way = v.perspective != 0.0 ? v.ahead + v.across * px.x + v.down * px.y : v.ahead;
    const float scale = v.perspective != 0.0 ? f.depth : 1.0, into = 1.0 / min(dot(way, f.flat), -.06 * length(way));
    o.across = v.across * scale, o.down = v.down * scale;
    o.across -= way * (dot(o.across, f.flat) * into), o.down -= way * (dot(o.down, f.flat) * into);
    const float3 large = max(abs(s.position), abs(v.origin));
    o.at = s.position + f.flat * max(8.0 / 8388608.0 * max(max(large.x, large.y), max(large.z, f.depth)), .1 * sqrt(min(dot(o.across, o.across), dot(o.down, o.down))));
    if (f.samples != 15u) o.across = o.down = 0.0;
    return o;
}

// ---- the rays -----------------------------------------------------------------------------------------------------

struct Hit {
    float through;       // of light from beyond all things
    float before;        // and from what blocks: what the layers before it let by
    float fill;          // of a fill: what each thing on the way leaves of it by how far off it stands
    float far;           // of what blocks, which the rest is of; 1e9: nothing does
    uint draw, triangle; // the triangle by its place in the draw
    float2 corner;
};
float leaves(float t, float reach) { return t < reach ? .5 * t / reach : 1.0; }
#ifdef GLASS
uint takes(uint draw, uint triangle, float2 corner, float3x4 placed, float wide) {
    const uint word = words()[g.frame->takes + draw];
    return imaged(word) ? takenAt(uint64_t(g.frame), word, triangle, corner, placed, wide) : word;
}
#endif
RayDesc rayOf(float3 from, float3 way, float end) {
    RayDesc r;
    r.Origin = from, r.Direction = way, r.TMin = 0.0, r.TMax = end;
    return r;
}
// `width`: how far apart, at each metre, the rays are that share an answer.
Hit hitOf(float3 from, float3 way, uint moment, float width) {
    Hit o = { 1.0, 1.0, 1.0, 1e9, 0u, 0u, 0.0 };
    const RayDesc r = rayOf(from, way, 1e6);
#ifdef GLASS
    bool some = false;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(t.scene, RAY_FLAG_NONE, moment, r);
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            const uint take = takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), width * q.CandidateTriangleRayT());
            if (take >= kTakesAll) q.CommitNonOpaqueTriangleHit();
            else some = some || take != 0u;
        }
#else
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(t.scene, RAY_FLAG_NONE, moment, r);
    q.Proceed();
#endif
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
        o.through = 0.0, o.far = q.CommittedRayT(), o.fill = leaves(o.far, g.frame->reach);
        o.draw = q.CommittedInstanceID(), o.triangle = q.CommittedPrimitiveIndex(), o.corner = q.CommittedTriangleBarycentrics();
        const uint geometry = q.CommittedGeometryIndex();
        if (geometry != 0u) {
            uint* things = words() + g.frame->things;
            o.draw = things[things[2u * o.draw + 1u] + geometry - 1u];
        }
    }
#ifdef GLASS
    if (some) {  // what the layers before it take, in whole numbers, whose sums are the same in any order
        uint took = 0u, filled = 0u;
        RayQuery<RAY_FLAG_CULL_OPAQUE> l;
        l.TraceRayInline(t.scene, RAY_FLAG_NONE, moment, rayOf(from, way, min(o.far, 1e6)));
        while (l.Proceed())
            if (l.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && l.CandidateTriangleRayT() < o.far) {
                const float at = l.CandidateTriangleRayT();
                const uint take = takes(l.CandidateInstanceID() + l.CandidateGeometryIndex(), l.CandidatePrimitiveIndex(), l.CandidateTriangleBarycentrics(), l.CandidateObjectToWorld3x4(), width * at);
                took = min(took + take, kTakesAll);
                filled += uint(-log2(max(1.0 - (1.0 - lets(take)) * (1.0 - leaves(at, g.frame->reach)), 1e-6)) * float(kTakes) + .5);
            }
        o.before = lets(took), o.through *= o.before, o.fill *= lets(filled);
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
// A ray's numbers: the `i`th of its pixel's in each of as many pairs as are asked for, evenly spread over the pixel's rays.
struct Numbers {
    float2 offset;
    uint i, pair;
    [mutating] float2 next() {
        static const float2 kBy[8] = { float2(.7548776662, .5698402910), float2(.8191725134, .6710436067), float2(.6180339887, .4142135624), float2(.7320508076, .2360679775),
                                       float2(.6457513111, .3166247904), float2(.6055512755, .1231056256), float2(.3588989435, .7958315233), float2(.3851648071, .5677643628) };
        const float2 o = frac((pair & 1u) != 0u ? offset.yx * float(pair) * 1.32471796 : offset * float(1u + pair));
        const float2 v = frac(o + (float(i) + .5) * kBy[pair & 7u]);
        ++pair;
        return v;
    }
};

// ---- a lobe's rays --------------------------------------------------------------------------------------------------

float smith(float a2, float z) { return .5 * sqrt(1.0 + a2 * max(1.0 / (z * z) - 1.0, 0.0)) - .5; }
struct Mirrors {  // a surface's lobe, to take ways from
    float3x3 axes;
    float3 eye, stretched, flat;
    float a2, mine;
};
Mirrors mirrorsOf(Scattering s, float3 flat) {
    Mirrors o;
    o.axes = openFrame(s.normal), o.flat = flat;
    const float3 eye = mul(o.axes, s.toEye);
    o.eye = normalize(float3(eye.xy, max(eye.z, 1e-3)));
    o.a2 = s.width * s.width, o.mine = smith(o.a2, o.eye.z);
    o.stretched = normalize(float3(o.eye.xy * s.width, o.eye.z));
    return o;
}
// One by the visible normals; `share` is what the surface mirrors of the light along it, without what bounces more than once.
bool wayOf(Mirrors m, Scattering s, float2 u, out float3 way, out float3 share) {
    const float z = (1.0 - u.y) * (1.0 + m.stretched.z) - m.stretched.z, turn = 6.28318531 * u.x, side = sqrt(saturate(1.0 - z * z));
    const float3 c = float3(side * cos(turn), side * sin(turn), z) + m.stretched;
    const float3 slope = normalize(float3(c.xy * s.width, max(c.z, 1e-6)));
    const float with = max(dot(m.eye, slope), 0.0);
    const float3 local = 2.0 * with * slope - m.eye;
    way = 0.0, share = 0.0;
    if (local.z <= 0.0) return false;
    const float edge = 1.0 - with, edge2 = edge * edge;
    share = (s.f0 + (1.0 - s.f0) * (edge2 * edge2 * edge)) * ((1.0 + m.mine) / (1.0 + m.mine + smith(m.a2, local.z)));
    way = normalize(mul(local, m.axes));
    // Under the triangle's own plane there is only the surface itself, which a smooth normal does not have there.
    const float under = dot(way, m.flat);
    if (under < 1e-3) way = normalize(way + m.flat * (1e-3 - under));
    return true;
}

// ---- what a thing sends ---------------------------------------------------------------------------------------------

struct Met {
    Scattering s;
    float3 flat, from;  // its triangle's normal, to the side that it is seen from; and where rays begin
    float shut;         // of the light from all round, what its images take
};
// What a ray met, as the eye would see it from where the ray began. `wide`: the ray's width there.
Met metAt(Hit h, float3 from, float3 way, float wide) {
    Met o;
    DrawRec d = SHADED->draws[h.draw];
    const uint id = words()[g.frame->things + 2u * h.draw] + h.triangle;
    const Corners c = cornersOf(id, chunkOf(SHADED, id), d);
    const float3 w = float3(1.0 - h.corner.x - h.corner.y, h.corner);
    const float3 b = worldPoint(d, c.pb) - worldPoint(d, c.pa), e = worldPoint(d, c.pc) - worldPoint(d, c.pa), n = cross(b, e);
    const float area = max(dot(n, n), 1e-30);
    const bool front = dot(n, way) < 0.0;
    o.flat = n * ((front ? 1.0 : -1.0) / sqrt(area));
    if (d.meta.w != 0u) d.base.rgb = surfaceColour(d, dot(d.base.rgb, c.point(w)) + d.params.y);
    float3 normal = worldNormal(d, c.normal(w)), leant;
    if (hasImages(d)) {
        const float3 x = normalize(b) * wide, y = cross(o.flat, x);
        const float2 dx = float2(dot(cross(x, e), n), dot(cross(b, x), n)) / area, dy = float2(dot(cross(y, e), n), dot(cross(b, y), n)) / area;
        if (wearImagesAt(d, SHADED->draws, c, w, float3(-dx.x - dx.y, dx), float3(-dy.x - dy.y, dy), leant)) normal = leant;
    }
    normal = normalize(normal);
    if (front == (d.meta.y != 0u)) normal = -normal;
    holdMaterial(d);
    const float3 at = from + way * h.far;
    o.s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, at, normal, -way);
    o.shut = d.params.z;
    const float3 large = abs(at);
    o.from = at + o.flat * (8.0 / 8388608.0 * max(max(large.x, large.y), max(large.z, h.far)) + 1e-5 * h.far);
    return o;
}
float3 above(float3 way, float3 flat) {
    const float over = dot(way, flat);
    return over < 0.0 ? normalize(way - flat * over) : way;
}
// Of a lamp's light what arrives from the point `u` of it.
float lampOpen(Lamp l, Met m, float2 u, uint moment) {
    float3 way;
    float end = 1e6;
    if (l.kind == kLampRectangle) {
        way = l.at + l.x * (2.0 * u.x - 1.0) + l.y * (2.0 * u.y - 1.0) - m.from;
        end = length(way), way /= max(end, 1e-6);
    } else {
        const float3x3 axes = openFrame(l.at);
        const float r = l.size * sqrt(u.x), a = 6.28318531 * u.y;
        way = normalize(l.at + (axes[0] * cos(a) + axes[1] * sin(a)) * r);
    }
    if (dot(way, m.s.normal) <= 0.0) return 0.0;
    way = above(way, m.flat);
    if ((t.has & 1u) != 0u) {
        RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
        q.TraceRayInline(t.casters, RAY_FLAG_NONE, moment, rayOf(m.from, way, end));
        q.Proceed();
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) return 0.0;
    }
    uint took = 0u;
#ifdef GLASS
    if ((t.has & 2u) != 0u) {
        RayQuery<RAY_FLAG_NONE> q;
        q.TraceRayInline(t.veils, RAY_FLAG_NONE, moment, rayOf(m.from, way, end));
        while (q.Proceed())
            if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
                took = min(took + takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), .01), kTakesAll);
        if (took >= kTakesAll) return 0.0;
    }
#endif
    return lets(took);
}
float3 skyAlong(AroundLight c, float3 way) { return skyRadiance(way.z, c.overhead.rgb, c.horizon.rgb, c.ground.rgb); }
float3 fillOf(AroundLight c, float3 normal) { return c.fill.rgb * max(1.0 + dot(c.lean.xyz, normal), 0.0); }

// What a ray that `h` ends brings, with what that thing mirrors followed for as long as it meets polished things, no more than
// `steps` of them. After the last a lobe finds the sky where that is open, and of a fill what the nearness of things leaves.
float3 sentBy(Hit h, float3 from, float3 way, float wide, uint moment, inout Numbers u) {
    const AroundLight c = *sky();
    float3 light = 0.0, part = h.before;
    for (uint step = 1u;; ++step) {
        const Met m = metAt(h, from, way, wide);
        Lobe lobe = lobeOf(m.s);
        shapeLobe(lobe, m.s, lobes());
        light += part * m.s.emitted;
        for (uint k = 0; k < g.frame->lamps; ++k) {
            const LampLight one = lampLight<kLitLamps>(m.s, lobe, lamps()[k]);
            const float2 at = u.next();
            if (one.cosine <= 0.0) continue;
            const float3 all = one.total();
            if (any(all > 0.0)) light += part * all * ((g.frame->casts >> 4u * k & 15u) != 0u ? lampOpen(lamps()[k], m, at, moment) : 1.0);
        }
        const float3 fill = fillOf(c, m.s.normal), round = part * (1.0 - m.shut);
        const float2 a = u.next();
        {   // its matte light from all round, by one ray
            const float r = sqrt(a.x), turn = 6.28318531 * a.y;
            const float3 to = above(normalize(mul(float3(r * cos(turn), r * sin(turn), sqrt(max(1.0 - a.x, 1e-6))), openFrame(m.s.normal))), m.flat);
            const Hit met = hitOf(m.from, to, moment, .3);
            light += round * lobe.matte * (skyAlong(c, to) * met.through + fill * met.fill);
        }
        float3 share, to;
        if (!wayOf(mirrorsOf(m.s, m.flat), m.s, u.next(), to, share)) return light;
        share *= lobe.bounces;
        const Hit next = hitOf(m.from, to, moment, m.s.width);
        const float on = step < g.frame->steps && next.far < 1e6 ? polished(m.s, lobe) : 0.0;
        light += round * share * (skyAlong(c, to) * next.through + fill * lerp(next.fill, next.through, on));
        if (on <= 0.0) return light;
        part = round * share * (on * next.before);
        wide = next.far * m.s.width, from = m.from, way = to, h = next;
    }
}

struct Heard {
    float3 open, all;   // of the sky, of all that the lobe would have of it
    float3 sent, whole; // by what stands in the way; and what a light of one from all sides would give
    float filled, fill; // of a fill
    float low, high;    // the least and the most light along a way
};
Heard ask(Asking v, uint2 p, uint count) {
    Heard o = (Heard)0;
    o.low = 1e9;
    const Scattering s = v.s;
    const AroundLight c = *sky();
    const float3 fill = fillOf(c, s.normal);
    const Mirrors m = mirrorsOf(s, v.flat);
    const float2 offset = offsetOf(p);
    for (uint i = 0; i < count; ++i) {
        Numbers u = { offset, i, 0u };
        float3 way, share;
        const float2 lobe = u.next(), place = u.next() - .5;
        if (!wayOf(m, s, lobe, way, share)) continue;
        const uint moment = momentOf(i + uint(offset.x * 8.0));
        const float3 from = v.at + v.across * place.x + v.down * place.y, along = skyAlong(c, way);
        const Hit hit = hitOf(from, way, moment, s.width);
        float3 sent = 0.0;
        if (g.frame->steps != 0u) {
            if (hit.far < 1e6) sent = sentBy(hit, from, way, hit.far * s.width, moment, u);
        }
        const float left = g.frame->steps != 0u ? hit.through : hit.fill;
        o.all += share * along, o.open += share * along * hit.through;
        o.whole += share, o.sent += share * sent;
        o.fill += dot(share, float3(1)), o.filled += dot(share, float3(1)) * left;
        const float gets = dot(share * (along * hit.through + fill * left + sent), float3(1.0 / 3.0));
        o.low = min(o.low, gets), o.high = max(o.high, gets);
    }
    return o;
}
// As shares; where a lobe has none of the light, as `told`.
float4 sharesOf(Heard h, float4 told) {
    return float4(select(h.all > 1e-9, h.open / max(h.all, 1e-9), told.rgb), h.fill > 1e-9 ? h.filled / h.fill : told.w);
}

void keep(uint2 p, uint index, float4 v, float3 sent) {
    if (index == kFirstSurface) t.light.Store(int2(p), v), t.sent.Store(int2(p), float4(sent, 0.0));
    else t.rest[index] = packAround(v), t.restSent[index] = packAround(float4(sent, 0.0));
}
void keep(uint2 p, uint index, Asking v, Heard h) {
    keep(p, index, lerp(v.told, sharesOf(h, v.told), v.weight), v.weight * h.sent / max(h.whole, 1e-9));
}

groupshared uint groupRest, groupAsked;
static const uint kAsks = 1u << 31, kUnsure = 1u << 30;
static const float kDiffer = .2;  // light that is so much more or less than a pixel's is seen

[shader("compute")]
[numthreads(8, 8, 1)]
void csFirst(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    t = *(MirrorTable*)g.table;
    if (at == 0u) groupRest = 0u, groupAsked = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) g.own[1] = g.own[2] = 1u, g.own[kGiven] = g.frame->list, g.own[kGiven + 1u] = g.frame->room;
    if (all(id.xy < size())) {
        const uint2 p = id.xy;
        const Surfaces surfaces = { t.others, t.k, t.s, t.more };
        const uint count = surfaceCount(surfaces, int2(p));
        if (count == 0u) keep(p, kFirstSurface, kNotAsked, 0.0), g.state[stateAt(p, kFirstSurface)] = 0u;
        for (uint k = 0; k < count; ++k) {
            const Surface f = surfaceAt(surfaces, int2(p), k);
            if (k != 0u) InterlockedMax(groupRest, f.index + 1u);
            if (k != 0u && f.index >= g.frame->room) break;
            const Asking v = askingOf(p, f);
            uint2 state = 0u;
            if (v.weight > 0.0) {
                InterlockedAdd(groupAsked, 1u);
                const Heard h = ask(v, p, g.frame->first);
                const float mean = .5 * (h.low + h.high) + v.matte;
                state = uint2(kAsks | (h.high - h.low > kDiffer * mean ? kUnsure : 0u) | f32tof16(mean), octahedral(v.s.normal, 14));
                keep(p, f.index, v, h);
            } else keep(p, f.index, kNotAsked, 0.0);
            g.state[stateAt(p, f.index)] = state;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at != 0u) return;
    if (groupRest != 0u) InterlockedMax(g.own[kRest], groupRest);
    if (groupAsked != 0u) InterlockedAdd(g.own[kAsked], groupAsked);
}

bool unsure(uint2 p, uint2 is) {
    if ((is.x & kUnsure) != 0u) return true;
    const float mine = f16tof32(is.x & 0xffffu);
    const float3 normal = fromOctahedral(is.y, 14);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const int2 q = int2(p) + int2(x, y);
            if (any(q < 0) || any(q >= int2(size()))) continue;
            const uint2 s = g.state[stateAt(uint2(q), kFirstSurface)];
            if ((s.x & kAsks) == 0u || dot(fromOctahedral(s.y, 14), normal) < .97) continue;
            if (abs(f16tof32(s.x & 0xffffu) - mine) > kDiffer * mine) return true;
        }
    return false;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csJudge(uint3 id : SV_DispatchThreadID) {
    t = *(MirrorTable*)g.table;
    if (any(id.xy >= size())) return;
    const uint2 p = id.xy;
    const uint count = t.k.Load(int3(p, 0)).y >> 28, more = count > 1u ? t.more.Load(int3(p, 0)) : 0u;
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
    t = *(MirrorTable*)g.table;
    if (id.x >= min(g.own[kCount], g.frame->list)) return;
    const uint at = g.own[kOwnHead + 2u * id.x];
    const uint2 p = uint2(at & 0xffffu, at >> 16);
    const Surfaces surfaces = { t.others, t.k, t.s, t.more };
    const Surface f = surfaceAt(surfaces, int2(p), g.own[kOwnHead + 2u * id.x + 1u]);
    const Asking v = askingOf(p, f);
    keep(p, f.index, v, ask(v, p, g.frame->own));
}
