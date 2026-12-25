//! targets spirv
// What a view's polished surfaces mirror, by rays along their lobes: how much of the light from all round arrives, where the
// eight numbers that the sky's node says of a place (sky/parts.slang's Opens) can't tell, since the lobe is narrower than
// those hold; and what the things that stand in its way send (cpp/render/sky/mirror.h says what goes in and comes out). The
// rays are GGX's visible normals'. What they find open is a share of what the same rays would find were nothing in the way:
// with nothing there the light is the closed form's, exactly.
//
//   csFirst  every surface that asks sends a ray or a few, each pixel of 4 x 4 others of one even set
//   csShare  and takes its neighbours' too, what each has met as its own lobe sees that. Those that this leaves uncertain by
//            as much as is seen are listed: a thin tube, whose neighbours look elsewhere; an edge in what is mirrored
//   csOwn    and send some more, further on in the same even set
//   csJoin   and add what those have heard
//   csOver   three times: a pixel's mean with those of its surface about it, 1, 2 and 4 pixels apart
//
// What a ray meets is lit as the view has it where the view shows that place, and by rays of its own elsewhere. A pixel's
// rays are the same wherever the camera stands still. Each has a moment of the shutter to itself.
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
    uint steps;        // how many things after another are followed at most; 0: what stands in the way is black
    float least;       // and only as long as this much of what the next one sends would be seen, coming in over as much again
    uint mask;         // the shutter's moments that the view shows
    uint room;         // records of the pixels' other surfaces
    uint list;         // surfaces that may be listed
    float reach;       // metres: what stands further off takes nothing of a fill
    uint lit;          // SurfaceCamera and what follows it,
    uint lamps, kinds; // how many of them, and Lit's
    uint casts;        // LampShares::where
    uint takes;        // Takes; 0: nothing is translucent
    uint things;       // three words a draw: the number of its first triangle (shade.slang), or 0 and where, from here, the Chunk
                       // of a copied one is; and where the draws of a structure that begins with it are, the second first
    float seen;        // codes of 255: a surface that is less certain than this sends more rays
    uint times;        // how often such a one stands in the list at most, by how many times that it is off
    uint set;          // which place in the row of rays' numbers the frame's begin at
    uint overs;        // passes of csOver
    uint pad0, pad1;
    float turns, apart, bent, dulls;
    float4 trying;
};
// What a pass reads by address and handle, one row a pass; mirror.cpp's MirrorTable.
struct MirrorTable {
    uint4* others;       // Surfaces::rest
    uint2* rest;         // the product's two
    uint4* roundRest;    // what the sky's node says: LitRound's
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> part, a, b;
    DescriptorHandle<WTexture2D<float4>> light;
    CastScene scene;     // all that is in the light's way
    CastScene casters;   // what throws a lamp's shadow, opaque,
    CastScene veils;     // and what does and is not
    uint roundRoom;      // records of roundRest
    uint has;            // 1: `casters`, 2: `veils`
    LampShares shares;   // how much of each lamp arrives in the view; where `where` is 0 there are none
};
struct Mirror {
    MirrorFrame* frame;
    Shaded* shaded;
    uint* own;           // the list's dispatch, and the counts below; then the surfaces, two words each: the pixel, and which of
                         // its surfaces with, from the 8th bit on, the how manieth time it is
    Ray* rays;           // by pixel, then by Surface::index, `first` each
    uint* listed;        // likewise: 0, or one more than its first place in the list, and from kTimes on how many it has after that
    Ray* more;           // of the list, `own` each
    uint64_t table;      // MirrorTable
    Kept* kept;          // by pixel, and again: csOver reads one of the two and writes the other
    Side* sides;         // by pixel
    uint* tiles;         // a dispatch of those that ask, and from kTilesHead on which they are
    uint pass;           // csOver's
};
// What a pixel's first surface has heard, a mean over its lobe and how sure it is.
struct Kept {
    uint2 other;    // halves: what things send, less what they keep out; and all of the light, grey
    uint off, near; // halves: what the grey may be off by, and how many rays it is worth; one over how far off things stand
};
// And where that is.
struct Side {
    float depth;
    uint normal;    // octahedral, 16 bits an axis
    uint draw;      // 1 more than its number; 0: it asks nothing
    uint weight;    // halves: Asking's, and the lobe's width
    uint lit;       // halves: what of a light of one from all sides the lobe gives, grey, and Asking::matte
    uint pad;
};
// What one ray of a surface that asks has brought, for that surface and those about it.
struct Ray {
    uint way;       // where it went, 16 bits an axis
    uint far;       // halves: how far to what it met, and how much of the sky came through
    uint sent;      // what that thing sent, a shared exponent's
    float density;  // of the ways that its surface takes, there; 0: it has none, less than 0: the surface asks nothing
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
static const uint kTimes = 28u;  // a surface stands in the list as often as it is unsure
static const uint kCount = 4u, kRest = 5u, kGiven = 6u, kAsked = 8u;

uint2 size() { return uint2(camera()->width, camera()->height); }
uint rayAt(uint2 p, uint index) { return (index == kFirstSurface ? p.y * size().x + p.x : size().x * size().y + index) * g.frame->first; }

// ---- who asks -----------------------------------------------------------------------------------------------------

// From the first width of a lobe (GGX's alpha) on what the eight numbers say comes in, and at the second it is all there is;
// a metal's; what is none, whose matte light is most of it, ends before, so that a solid as it comes (roughness .5) asks nothing.
// And the share of an even light that is mirrored: under the first it is not seen, from the second on it counts in full.
static const float kNarrow = .15, kWide = .3, kWidePlain = .25, kLittle = .08, kMuch = .2;
float widest(float3 f0) { return lerp(kWidePlain, kWide, saturate(5.0 * max(f0.r, max(f0.g, f0.b)) - .2)); }
float polished(Scattering s, Lobe lobe) {
    const float mirrors = dot(lobe.reflected * lobe.bounces, float3(1)), share = mirrors / max(mirrors + dot(lobe.matte, float3(1)), 1e-6);
    return (1.0 - smoothstep(kNarrow, widest(s.f0), s.width)) * smoothstep(kLittle, kMuch, share);
}

struct Asking {
    float weight;     // of what the rays say; 0: it asks for nothing
    Scattering s;
    float matte;      // its other light, about: what the noise of the mirrored part is seen beside
    float3 flat;
    float3 at, across, down;  // where the rays begin: on the surface, off itself; and over which part of the pixel
};
Asking askingOf(uint2 p, Surface f) {
    Asking o = (Asking)0;
    if (!f.lit) return o;
    const Chunk chunk = chunkOf(SHADED, f.triangle);
    if (!hasImages(chunk.looks)) {
        const Look as = lookOf(chunk);
        if (as.emission.w * as.emission.w >= (as.params.x > 0.0 ? kWide : kWidePlain)) return o;
    }
    Look d;
    bool leans;
    float open;
    const LitRound at = { t.roundRest, t.part, t.a, t.b, t.roundRoom, 0u };
    Round round = roundIn(at, int2(p), f, false, 0.0);  // which can't say that nothing stands in a narrow lobe's way
    Scattering s = scatteringOf(camera(), nullptr, f, int2(p), d, leans, open);
    if (wearsShader(d)) return o;  // what a package's shader makes of it is not known here
    if (!leans && s.width < .1) {  // the record's normal is told to a thousandth, which steps in what a polished bent thing mirrors
        const Placed place = placeOf(chunk);
        const Corners c = cornersOf(f.triangle, chunk, place);
        const float3 w = max(c.shares(float2(p) + f.place, pictureSize()), 0.0), n = normalize(place.normal(c.normal(w)));
        if (dot(n, n) > .5) s.normal = dot(n, s.normal) < 0.0 ? -n : n, s.nv = viewCosine(s.normal, s.toEye);
    }
    const Lobe lobe = lobeOf(s);
    o.weight = polished(s, lobe);
    if (o.weight <= 0.0) return o;
    if (leans) round.part = leantSky(round.part, f.normal.z, s.normal.z);
    const AroundLight c = *sky();
    o.matte = dot(lobe.matte * (c.overhead.rgb * round.part.x + c.horizon.rgb * round.part.y + c.ground.rgb * round.part.z + c.fill.rgb * round.part.w), float3(1.0 / 3.0));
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
    float3x4 placed;     // the thing, from its mesh to the scene
};
float leaves(float t, float reach) { return t < reach ? .5 * t / reach : 1.0; }  // of a fill, what a thing at `t` does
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
        o.draw = q.CommittedInstanceID(), o.triangle = q.CommittedPrimitiveIndex(), o.corner = q.CommittedTriangleBarycentrics(), o.placed = q.CommittedObjectToWorld3x4();
        const uint geometry = q.CommittedGeometryIndex();
        if (geometry != 0u) {
            uint* things = words() + g.frame->things;
            o.draw = things[things[3u * o.draw + 2u] + geometry - 1u];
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
// A ray's numbers, by its place in one long row in which those that follow one another lie evenly, any so many of them. The
// pixels stand in that row as they do in Morton's order: 4 x 4 of them, 8 x 8 and so on are an even set each, and another.
struct Numbers {
    uint i, pair;
    [mutating] float2 next() {
        static const uint2 kBy[8] = { uint2(3242174889u, 2447445415u), uint2(3518319155u, 2882110345u), uint2(2654435769u, 1779033705u), uint2(3144134279u, 1013904243u),
                                      uint2(2773480763u, 1359893121u), uint2(2600822925u, 528734637u), uint2(1541459225u, 3418070367u), uint2(1654270251u, 2438529371u) };
        const uint k = pair & 7u, turn = pair >> 3;
        const uint2 v = i * (turn == 0u ? kBy[k] : kBy[k].yx * (2u * turn + 1u)) + uint2(0x9e3779b9u, 0x7f4a7c15u) * (pair + 1u);
        ++pair;
        return float2(v >> 8) * (1.0 / 16777216.0);
    }
};
uint spreadBits(uint v) {
    v = (v | v << 4) & 0x0f0f0f0fu, v = (v | v << 2) & 0x33333333u;
    return (v | v << 1) & 0x55555555u;
}

// ---- a lobe's rays --------------------------------------------------------------------------------------------------

// Nine bits for each colour and five for their exponent, as the shared-exponent texture format has them.
float powerOfTwo(int e) { return asfloat(uint(e + 127) << 23); }
uint sharedExponent(float3 c) {
    c = clamp(c, 0.0, 65408.0);
    const float top = max(max(c.r, c.g), c.b);
    int e = top > 0.0 ? max(int(asuint(top) >> 23) - 127, -16) + 1 : -15;
    if (uint(top * powerOfTwo(9 - e) + 0.5) == 512u) ++e;
    const uint3 m = uint3(c * powerOfTwo(9 - e) + 0.5);
    return m.x | m.y << 9 | m.z << 18 | uint(e + 15) << 27;
}
float3 fromSharedExponent(uint w) { return float3(uint3(w, w >> 9, w >> 18) & 511u) * powerOfTwo(int(w >> 27) - 24); }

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
// How thickly the ways that wayOf takes lie about one, `slope` half way to it; and what the surface mirrors of the light along it,
// as far as that is more than wayOf's `share` for one way.
float densityOf(Mirrors m, float3 slope) {
    const float d = slope.z * slope.z * m.a2 + dot(slope.xy, slope.xy);  // the usual form's 1 is lost beside a mirror's a2
    return m.a2 / (3.14159265 * d * d) / ((1.0 + m.mine) * 4.0 * m.eye.z);
}
// One by the visible normals; `share` is what the surface mirrors of the light along it, without what bounces more than once.
bool wayOf(Mirrors m, Scattering s, float2 u, out float3 way, out float3 share, out float density) {
    const float z = (1.0 - u.y) * (1.0 + m.stretched.z) - m.stretched.z, turn = 6.28318531 * u.x, side = sqrt(saturate(1.0 - z * z));
    const float3 c = float3(side * cos(turn), side * sin(turn), z) + m.stretched;
    const float3 slope = normalize(float3(c.xy * s.width, max(c.z, 1e-6)));
    const float with = max(dot(m.eye, slope), 0.0);
    const float3 local = 2.0 * with * slope - m.eye;
    way = 0.0, share = 0.0, density = densityOf(m, slope);
    if (local.z <= 0.0) return false;
    const float edge = 1.0 - with, edge2 = edge * edge;
    share = (s.f0 + (1.0 - s.f0) * (edge2 * edge2 * edge)) * ((1.0 + m.mine) / (1.0 + m.mine + smith(m.a2, local.z)));
    way = normalize(mul(local, m.axes));
    // Under the triangle's own plane there is only the surface itself, which a smooth normal does not have there.
    const float under = dot(way, m.flat);
    if (under < 1e-3) way = normalize(way + m.flat * (1e-3 - under));
    return true;
}

// What the surface mirrors along a way that another's ray went, and how thickly its own lie there: 0 for one that it has not.
float3 shareOf(Mirrors m, Scattering s, float3 way, out float density) {
    density = 0.0;
    const float3 local = mul(m.axes, way);
    if (local.z <= 0.0 || dot(way, m.flat) <= 0.0) return 0.0;
    const float3 slope = normalize(local + m.eye);
    const float edge = 1.0 - max(dot(m.eye, slope), 0.0), edge2 = edge * edge;
    density = densityOf(m, slope);
    return (s.f0 + (1.0 - s.f0) * (edge2 * edge2 * edge)) * ((1.0 + m.mine) / (1.0 + m.mine + smith(m.a2, local.z)));
}

// ---- what a thing sends ---------------------------------------------------------------------------------------------

struct Met {
    Scattering s;
    float3 flat, from;  // its triangle's normal, to the side that it is seen from; and where rays begin
    float shut;         // of the light from all round, what its images take
    float bent;         // how much its smooth normal turns in a metre, over all ways along it
};
// What a ray met, as the eye would see it from where the ray began. `wide`: the ray's width there.
Met metAt(Hit h, float3 from, float3 way, float wide) {
    Met o;
    uint* things = words() + g.frame->things;
    const uint id = things[3u * h.draw];
    const Chunk chunk = id != 0u ? chunkOf(SHADED, id) : *(Chunk*)(things + things[3u * h.draw + 1u]);
    Look d = lookOf(chunk);
    Placed place;
    place.x = h.placed._m00_m10_m20, place.y = h.placed._m01_m11_m21, place.z = h.placed._m02_m12_m22, place.at = h.placed._m03_m13_m23;
    place.side = dot(cross(place.x, place.y), place.z) < 0.0 ? -1.0 : 1.0, place.mirrored = false;
    const Mesh mesh = ((Mesh*)(SHADED + 1))[chunk.mesh];
    uint* corners = mesh.indices + chunk.indices + 3u * h.triangle;
    Corners c = (Corners)0;
    c.vertices = mesh.vertices, c.at = uint3(corners[0], corners[1], corners[2]);
    c.pa = words3(c.vertices + 6u * c.at.x), c.pb = words3(c.vertices + 6u * c.at.y), c.pc = words3(c.vertices + 6u * c.at.z);
    const float3 w = float3(1.0 - h.corner.x - h.corner.y, h.corner);
    const float3 b = place.way(c.pb - c.pa), e = place.way(c.pc - c.pa), n = cross(b, e) * place.side;
    const float area = max(dot(n, n), 1e-30);
    const bool front = dot(n, way) < 0.0;
    o.flat = n * ((front ? 1.0 : -1.0) / sqrt(area));
    if (d.meta.w != 0u) d.base.rgb = surfaceColour(d, dot(d.base.rgb, c.point(w)) + d.params.y);
    float3 normal = place.normal(c.normal(w)), leant;
    if (hasImages(chunk.looks)) {
        const float3 x = normalize(b) * wide, y = cross(o.flat, x), turned = n * place.side;
        const float2 dx = float2(dot(cross(x, e), turned), dot(cross(b, x), turned)) / area, dy = float2(dot(cross(y, e), turned), dot(cross(b, y), turned)) / area;
        if (wearImagesAt(d, place, SHADED->draws, c, w, float3(-dx.x - dx.y, dx), float3(-dy.x - dy.y, dy), leant)) normal = leant;
    }
    const float3 of = normalize(place.normal(c.normal(float3(1.0, 0.0, 0.0)))), beside = normalize(place.normal(c.normal(float3(0.0, 1.0, 0.0)))) - of,
                 over = normalize(place.normal(c.normal(float3(0.0, 0.0, 1.0)))) - of;
    const float side = length(b), along = dot(b, e) / (side * side);
    const float3 turnsX = beside / side, turnsY = (over - beside * along) * (side / sqrt(area));
    o.bent = sqrt(.5 * (dot(turnsX, turnsX) + dot(turnsY, turnsY)));
    normal = normalize(normal);
    if (!front) normal = -normal;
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
// How much of what a lamp gives comes along a way, but for a factor: of a thing's lobe, about whose way there `density` lie, and its
// matte part.
float bringsAlong(Scattering s, Mirrors lobe, float matte, float3 way, out float density) {
    const float3 share = shareOf(lobe, s, way, density);
    return matte * max(dot(way, s.normal), 0.0) + dot(share, float3(1)) * density;
}
// The rectangle that a way from `from` meets: how far off, or less than 0.
float meetsAt(Lamp l, float3 from, float3 way) {
    const float3 n = cross(l.x, l.y), to = l.at - from;
    const float along = dot(way, n), at = dot(to, n) / (abs(along) > 1e-12 ? along : 1e-12);
    const float3 on = way * at - to;
    return at > 0.0 && abs(dot(on, l.x)) <= dot(l.x, l.x) && abs(dot(on, l.y)) <= dot(l.y, l.y) ? at : -1.0;
}
// Of a lamp's light what arrives, by one of its points. Of a rectangle's the point is one of four, two spread evenly and two where
// the thing's lobe finds it, drawn by how much each brings: its near end more than its far one, a mirror what it shows.
// `s`: the thing, its lobe as wide as its light was worked out by; `matte`: its matte part over pi.
float lampOpen(Lamp l, Met m, Scattering s, float matte, inout Numbers u, uint moment) {
    float3 way = 0.0;
    float end = 1e6;
    if (l.kind == kLampRectangle) {
        const Mirrors lobe = mirrorsOf(s, m.flat);
        const float area = 4.0 * length(cross(l.x, l.y));
        float sum = 0.0, pick = u.next().x;
        for (uint i = 0; i < 4u; ++i) {
            const float2 of = u.next();
            float3 to, unused;
            float far, density;
            if (i < 2u) {
                to = l.at + l.x * (2.0 * of.x - 1.0) + l.y * (2.0 * of.y - 1.0) - m.from;
                far = length(to), to /= max(far, 1e-6);
            } else {
                if (!wayOf(lobe, s, of, to, unused, density)) continue;
                far = meetsAt(l, m.from, to);
                if (far < 0.0) continue;
            }
            const float brings = bringsAlong(s, lobe, matte, to, density);
            const float evenly = far * far / max(abs(dot(to, normalize(cross(l.x, l.y)))) * area, 1e-9), weight = brings / (evenly + density);
            if (weight <= 0.0) continue;
            sum += weight;
            const float share = weight / sum;
            if (pick < share) way = to, end = far, pick /= share;
            else pick = (pick - share) / (1.0 - share);
        }
        if (sum <= 0.0) return 0.0;
    } else {
        const float2 of = u.next();
        const float3x3 axes = openFrame(l.at);
        const float r = l.size * sqrt(of.x), a = 6.28318531 * of.y;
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
// What the view says of the light at a place, where it shows it: which of its surfaces that is.
bool shownAt(Met m, out Surface found, out int2 p) {
    const SurfaceCamera v = *camera();
    found = {};
    const float3 to = m.s.position - v.origin;
    // The pixel's two numbers by the axes' own lengths: they stand square to one another and to the way ahead of the middle.
    const float3 n = cross(v.across, v.down);
    const float depth = v.perspective != 0.0 ? dot(to, n) / dot(v.ahead, n) : 0.0;
    p = 0;
    if (v.perspective != 0.0 && depth <= 0.0) return false;
    const float3 aside = v.perspective != 0.0 ? to / depth - v.ahead : to - v.ahead * (dot(to, n) / dot(v.ahead, n));
    const float2 at = float2(dot(aside, v.across) / dot(v.across, v.across), dot(aside, v.down) / dot(v.down, v.down));
    if (any(at < 0.0) || any(at >= float2(v.width, v.height))) return false;
    p = int2(at);
    const Surfaces surfaces = { t.others, t.k, t.s, t.more };
    const uint count = min(surfaceCount(surfaces, p), 2u);
    for (uint k = 0; k < count; ++k) {
        found = surfaceAt(surfaces, p, k);
        if (!found.lit || dot(found.flat, m.flat) < .9) continue;
        const float off = dot(surfacePoint(camera(), p, found) - m.s.position, found.flat);
        if (abs(off) < 1.5 * (v.perspective != 0.0 ? v.pixel * found.depth : v.pixel) + 1e-5 * length(to)) return true;
    }
    return false;
}
float3 skyAlong(AroundLight c, float3 way) { return skyRadiance(way.z, c.overhead.rgb, c.horizon.rgb, c.ground.rgb); }
float3 fillOf(AroundLight c, float3 normal) { return c.fill.rgb * max(1.0 + dot(c.lean.xyz, normal), 0.0); }

// What a ray that `h` ends brings, of which the asking surface mirrors `share`, with what that thing mirrors followed for as long
// as the things it meets are polished and what comes by them would be seen, no more than `steps` of them. After the last a lobe
// finds the sky where that is open, and of a fill what the nearness of things leaves.
// `width`: the lobe's that the way was taken from.
float3 sentBy(Hit h, float3 from, float3 way, float width, float3 share, uint moment, inout Numbers u) {
    const AroundLight c = *sky();
    float3 light = 0.0, part = h.before;
    const float first = max(share.r, max(share.g, share.b));
    for (uint step = 1u;; ++step) {
        const Met m = metAt(h, from, way, h.far * width);
        Lobe lobe = lobeOf(m.s);
        shapeLobe(lobe, m.s, lobes());
        light += part * m.s.emitted;
        Surface shown;
        int2 p;
        const bool seen = shownAt(m, shown, p);
        // What a lamp gives is met on one way of all that the lobe before takes: it is as wide as the two lobes are together, and as
        // the thing's normal turns over what that lobe covers of it, so that a small bright one is not left to a few rays.
        Scattering dull = m.s;
        const float turns = 2.0 * h.far * width * m.bent * g.frame->bent;
        dull.width = min(sqrt(dull.width * dull.width + g.frame->dulls * width * width + turns * turns), 1.0);
        Lobe wider = lobeOf(dull);
        shapeLobe(wider, dull, lobes());
        // Its lamps: as they arrive in the view; else one of them, drawn by how much it gives, is asked by a ray.
        const float2 of = u.next();
        float3 kept = 0.0;
        float sum = 0.0;
        uint which = ~0u;
        for (uint k = 0; k < g.frame->lamps; ++k) {
            const LampLight one = lampLight<kLitLamps>(dull, wider, lamps()[k]);
            if (one.cosine <= 0.0) continue;
            const float3 all = one.total();
            const float weighs = dot(all, float3(1));
            if (weighs <= 0.0) continue;
            if (seen) light += part * all * lampArrives(t.shares, p, shown, k);
            else if ((g.frame->casts >> 4u * k & 15u) == 0u) light += part * all;
            else {
                sum += weighs;
                if (frac(of.x + float(k) * .618034) * sum < weighs) which = k, kept = all / weighs;
            }
        }
        if (which != ~0u) light += part * kept * sum * lampOpen(lamps()[which], m, dull, dot(wider.matte, float3(1.0 / 3.14159265)), u, moment);
        const float3 fill = fillOf(c, m.s.normal), round = part * (1.0 - m.shut);
        const float2 a = u.next();
        const float shines = polished(m.s, lobe);
        // What is not in the view gets its light from all round by one ray: a matte way or a mirrored one, as the two count.
        float mirrors = 1.0;
        if (seen) {
            const LitRound at = { t.roundRest, t.part, t.a, t.b, t.roundRoom, 0u };
            const float4 arrives = leantSky(roundIn(at, p, shown, false, 0.0).part, shown.normal.z, m.s.normal.z);
            light += round * lobe.matte * (c.overhead.rgb * arrives.x + c.horizon.rgb * arrives.y + c.ground.rgb * arrives.z + fill * arrives.w);
            if (shines <= 0.0) {
                const Round about = roundIn(at, p, shown, false, 0.0);
                light += round * (skyLight(m.s, lobe, c.overhead.rgb, c.horizon.rgb, c.ground.rgb).mirrored * lobeOpen(m.s, about) + evenLight(m.s, lobe, fill).mirroredPart() * arrives.w);
                return light;
            }
        } else {
            const float r = sqrt(a.x), turn = 6.28318531 * a.y;
            const float3 to = above(normalize(mul(float3(r * cos(turn), r * sin(turn), sqrt(max(1.0 - a.x, 1e-6))), openFrame(m.s.normal))), m.flat);
            const float matte = dot(lobe.matte, float3(1)), glint = dot(lobe.reflected * lobe.bounces, float3(1));
            mirrors = matte <= 1e-4 * glint ? 1.0 : clamp(glint / max(matte + glint, 1e-9), .1, shines > 0.0 ? 1.0 : .9);
            if (u.next().x >= mirrors) {
                const Hit met = hitOf(m.from, to, moment, .3);
                return light + round * lobe.matte * (skyAlong(c, to) * met.through + fill * met.fill) / (1.0 - mirrors);
            }
        }
        float3 to;
        float density;
        if (!wayOf(mirrorsOf(m.s, m.flat), m.s, u.next(), to, share, density)) return light;
        share *= lobe.bounces / mirrors;
        const Hit next = hitOf(m.from, to, moment, m.s.width);
        const float3 left = round * share * next.before;
        const float on = step < g.frame->steps && next.far < 1e6 ? shines * saturate(first * max(left.r, max(left.g, left.b)) / g.frame->least - 1.0) : 0.0;
        light += round * share * (skyAlong(c, to) * next.through + fill * lerp(next.fill, next.through, on));
        if (on <= 0.0) return light;
        part = left * on;
        width = dull.width, from = m.from, way = to, h = next;
    }
}

// ---- a surface's own ------------------------------------------------------------------------------------------------

struct Heard {
    float3 other, whole; // what things send less what they keep out; and what a light of one from all sides would give
    float weight, squares, light, lights;  // of the rays, for how sure it is: sums of weights, their squares, light and its square
    float close;        // one over how far off things stand, about
};
// A ray that went `way`, on which so much of the sky and the fill came through and a thing sent `sent`; `share` is what the surface
// mirrors of it, `weight` how much the ray counts beside the others.
void hear(inout Heard o, AroundLight c, float3 fill, float3 way, float3 share, float through, float3 sent, float weight) {
    const float3 all = skyAlong(c, way) + fill, other = sent - all * (1.0 - through), counts = share * weight;
    o.whole += counts, o.other += counts * other;
    const float gets = dot(share * (all + other), float3(1.0 / 3.0));
    o.weight += weight, o.squares += weight * weight, o.light += weight * gets, o.lights += weight * gets * gets;
}
// The `i`th ray of a surface of pixel `p`.
Ray rayFor(Asking v, Mirrors m, AroundLight c, uint2 p, uint i) {
    Ray o = (Ray)0;
    // The first rays are one row, by pixels; the further ones another, 64 of a pixel's after another.
    const uint turn = spreadBits(p.x & 255u) | spreadBits(p.y & 255u) << 1, first = g.frame->first;
    Numbers u = { (i < first ? turn * first + i : (1u << 24) + turn * 64u + i - first) + g.frame->set * 0x1f35a7u, 0u };
    const uint moment = momentOf(u.i * 5u);
    float3 way, share, sent = 0.0;
    const float2 lobe = u.next(), place = u.next() - .5;
    if (!wayOf(m, v.s, lobe, way, share, o.density)) {
        o.density = 0.0;
        return o;
    }
    const float3 from = v.at + v.across * place.x + v.down * place.y;
    const Hit hit = hitOf(from, way, moment, v.s.width);
    if (g.frame->steps != 0u && hit.far < 1e6) sent = sentBy(hit, from, way, v.s.width, share, moment, u);
    o.way = octahedral(way, 16), o.far = packHalf2(min(hit.far, 6e4), hit.through);
    o.sent = sharedExponent(sent);
    return o;
}
void keep(uint2 p, uint index, float4 v) {
    if (index == kFirstSurface) t.light.Store(int2(p), v);
    else t.rest[index] = packAround(v);
}
float greyOf(Heard h) { return max(dot(h.whole, float3(1.0 / 3.0)), 1e-9); }
float3 otherOf(Heard h) { return h.other / max(h.whole, 1e-9); }
uint2 halves(float4 v) { return uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w)); }
float4 fromHalves(uint2 v) { return float4(unpackHalf2(v.x), unpackHalf2(v.y)); }
void keep(uint2 p, uint index, Asking v, Heard h) {
    if (index == kFirstSurface) {
        const float mean = h.light / max(h.weight, 1e-9), differs = max(h.lights / max(h.weight, 1e-9) - mean * mean, 0.0);
        const float count = 4.0 * h.weight * h.weight / max(h.squares, 1e-9), by = h.weight / greyOf(h);
        Kept o;
        o.other = halves(float4(otherOf(h), mean * by));
        o.off = packHalf2(sqrt(differs / max(count, 1.0)) * by, count), o.near = asuint(h.close);
        g.kept[p.y * size().x + p.x] = o;
        return;
    }
    keep(p, index, float4(otherOf(h), h.weight > 0.0 ? v.weight : 0.0));
}
// How many of 255 codes, about, the light that is heard may be off by: a code is 1 / 107 of the light there at white, less of it
// in the dark.
float offBy(Asking v, Heard h, float evenly) {
    const float mean = h.light / max(h.weight, 1e-9), differs = max(h.lights / max(h.weight, 1e-9) - mean * mean, 0.0);
    const float count = h.weight * h.weight / max(h.squares, 1e-9);
    return 107.0 * sqrt(differs / max(count * evenly, 1.0)) * v.weight * pow(max(mean + v.matte, .002), -.5833);
}

groupshared uint groupRest, groupAsked;
// The passes after the first go over the tiles of 8 x 8 where something asks.
static const uint kTilesHead = 4u;
uint2 tileAt(uint3 group, uint3 thread) {
    const uint word = g.tiles[kTilesHead + group.x];
    return uint2(word & 0xffffu, word >> 16) * 8u + thread.xy;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csFirst(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    t = *(MirrorTable*)g.table;
    if (at == 0u) groupRest = 0u, groupAsked = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) g.own[1] = g.own[2] = 1u, g.own[kGiven] = g.frame->list, g.own[kGiven + 1u] = g.frame->room, g.tiles[1] = g.tiles[2] = 1u;
    if (all(id.xy < size())) {
        const uint2 p = id.xy;
        const Surfaces surfaces = { t.others, t.k, t.s, t.more };
        const uint count = surfaceCount(surfaces, int2(p));
        if (count == 0u) keep(p, kFirstSurface, 0.0);
        g.rays[rayAt(p, kFirstSurface)].density = -1.0;
        g.sides[p.y * size().x + p.x].draw = 0u;
        const AroundLight c = *sky();
        for (uint k = 0; k < count; ++k) {
            const Surface f = surfaceAt(surfaces, int2(p), k);
            if (k != 0u) InterlockedMax(groupRest, f.index + 1u);
            if (k != 0u && f.index >= g.frame->room) break;
            const Asking v = askingOf(p, f);
            const uint to = rayAt(p, f.index);
            if (v.weight <= 0.0) {
                keep(p, f.index, 0.0), g.rays[to].density = -1.0;
                continue;
            }
            InterlockedAdd(groupAsked, 1u);
            if (k == 0u) {
                Side s;
                s.depth = f.depth, s.normal = octahedral(v.s.normal, 16), s.draw = drawOf(SHADED, f.triangle) + 1u, s.weight = packHalf2(v.weight, v.s.width);
                s.lit = packHalf2(dot(lobeOf(v.s).reflected, float3(1.0 / 3.0)), v.matte), s.pad = 0u;
                g.sides[p.y * size().x + p.x] = s;
            }
            const Mirrors m = mirrorsOf(v.s, v.flat);
            for (uint i = 0; i < g.frame->first; ++i) g.rays[to + i] = rayFor(v, m, c, p, i);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at != 0u) return;
    if (groupRest != 0u) InterlockedMax(g.own[kRest], groupRest);
    if (groupAsked != 0u) {
        InterlockedAdd(g.own[kAsked], groupAsked);
        uint place;
        InterlockedAdd(g.tiles[0], 1u, place);
        g.tiles[kTilesHead + place] = group.x | group.y << 16;
    }
}

// A pixel's neighbours in 5 x 5, the outermost by half, hold every one of the 4 x 4 by the same weight, so that a flat surface
// finds the same light from each of its pixels.
void take(inout Heard h, Asking v, Mirrors m, AroundLight c, float3 fill, Ray r, float3 at, float beside) {
    if (r.density <= 0.0) return;
    float3 way = fromOctahedral(r.way, 16);
    const float far = unpackHalf2(r.far).x, through = unpackHalf2(r.far).y;
    // From here to what the other surface's ray has met.
    if (far < 5.9e4) way = normalize(at + way * far - v.s.position);
    float density;
    const float3 share = shareOf(m, v.s, way, density);
    if (!(density > 0.0)) return;
    const float weight = beside * min(density / r.density, 2.0);
    if (weight < 1e-3) return;
    hear(h, c, fill, way, share, through, fromSharedExponent(r.sent), weight);
}

static const float kAside = 4.0;
// What a surface's rays and those of the 5 x 5 about it have heard; `all`: with its further ones.
Heard gather(uint2 p, Surface f, Asking v, Mirrors m, bool all) {
    const Surfaces surfaces = { t.others, t.k, t.s, t.more };
    const AroundLight c = *sky();
    const float3 fill = fillOf(c, v.s.normal);
    const float near = 4.0 * surfacePixel(camera(), f);
    Heard h = (Heard)0;
    // Where things stand close by, a neighbour a little aside sees past what is in the way here: how close is the harmonic mean of
    // how far the rays about went, and by that a neighbour counts less the further aside it is.
    float close = 0.0, some = 0.0;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            const int2 q = int2(p) + int2(x, y);
            if (any(q < 0) || any(q >= int2(size()))) continue;
            const Ray r = g.rays[rayAt(uint2(q), kFirstSurface)];
            if (r.density > 0.0) close += 1.0 / max(unpackHalf2(r.far).x, 1e-4), some += 1.0;
        }
    h.close = close / max(some, 1.0), close = kAside * h.close;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            const int2 q = int2(p) + int2(x, y);
            const bool mine = x == 0 && y == 0;
            if (any(q < 0) || any(q >= int2(size()))) continue;
            const uint index = mine ? f.index : kFirstSurface, from = rayAt(uint2(q), index);
            if (g.rays[from].density < 0.0) continue;
            float3 at = v.s.position;
            if (!mine) {
                const Surface o = surfaceAt(surfaces, q, 0u);
                at = surfacePoint(camera(), q, o);
                if (abs(dot(at - v.s.position, v.flat)) > near) continue;
            }
            const float3 aside = (at - v.s.position) * close;
            const float beside = (abs(x) == 2 ? .5 : 1.0) * (abs(y) == 2 ? .5 : 1.0) / (1.0 + dot(aside, aside));
            for (uint i = 0; i < g.frame->first; ++i) take(h, v, m, c, fill, g.rays[from + i], at, beside);
            if (!all || !mine) continue;
            const uint word = g.listed[from / g.frame->first];
            if (word == 0u) continue;
            const uint first = ((word & (1u << kTimes) - 1u) - 1u) * g.frame->own, end = first + ((word >> kTimes) + 1u) * g.frame->own;
            for (uint i = first; i < end; ++i) take(h, v, m, c, fill, g.more[i], at, beside);
        }
    return h;
}

// `codes`: what it may be off by. How often it stands in the list rises by so much of how many times too much that is.
static const float kRises = .7;
void list(uint2 p, uint k, uint at, float codes) {
    const float off = codes / max(g.frame->seen, 1e-3);
    if (off < 1.0) return;
    const uint times = uint(clamp(off * kRises, 1.0, float(g.frame->times)));
    uint o;
    InterlockedAdd(g.own[kCount], times, o);
    const uint end = min(o + times, g.frame->list);  // where there is more the frame is drawn again
    if (o >= end) return;
    InterlockedMax(g.own[0], (end + 63u) / 64u);
    for (uint n = 0; o + n < end; ++n) g.own[kOwnHead + 2u * (o + n)] = p.x | p.y << 16, g.own[kOwnHead + 2u * (o + n) + 1u] = k | n << 8;
    g.listed[at] = o + 1u | end - o - 1u << kTimes;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csShare(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    t = *(MirrorTable*)g.table;
    const uint2 p = tileAt(group, thread);
    if (any(p >= size())) return;
    const Surfaces surfaces = { t.others, t.k, t.s, t.more };
    const uint count = surfaceCount(surfaces, int2(p));
    if (count == 0u) g.listed[p.y * size().x + p.x] = 0u;
    for (uint k = 0; k < count; ++k) {
        const Surface f = surfaceAt(surfaces, int2(p), k);
        if (k != 0u && f.index >= g.frame->room) return;
        const uint own = rayAt(p, f.index), at = own / g.frame->first;
        g.listed[at] = 0u;
        if (g.rays[own].density < 0.0) continue;
        const Asking v = askingOf(p, f);
        const Heard h = gather(p, f, v, mirrorsOf(v.s, v.flat), false);
        // The even set is surer than as many rays thrown would be.
        keep(p, f.index, v, h);
        if (g.frame->own == 0u || k == 0u) continue;
        if (h.weight * h.weight > 4.0 * h.squares) list(p, k, at, offBy(v, h, 4.0));
        else list(p, k, at, 1e9);
    }
}

// What the means of a surface about a pixel are off by, taken together, and are: where all of a pixel's rays have missed what
// is bright it does not know so, but those about it do. `apart` pixels lie between the ones that are asked.
float2 offAbout(Kept* from, int2 p, uint draw, int apart, out float grey, out float near) {
    const int2 all = int2(size());
    float errors = 0.0, light = 0.0, seen = 0.0, count = 0.0;
    near = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            const int2 q = clamp(p + int2(x, y) * apart, 0, all - 1);
            const uint j = uint(q.y * all.x + q.x);
            if (g.sides[j].draw != draw) continue;
            const Kept k = from[j];
            const float e = unpackHalf2(k.off).x;
            errors += e * e, count += unpackHalf2(k.off).y, light += unpackHalf2(k.other.y).y, near += asfloat(k.near), seen += 1.0;
        }
    grey = light / seen, near /= seen;
    // As if one more ray had brought what all bring.
    const float one = grey / max(count / seen, 1.0);
    return float2(errors / seen, one * one);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csList(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    t = *(MirrorTable*)g.table;
    const uint2 p = tileAt(group, thread);
    if (any(p >= size())) return;
    const uint here = p.y * size().x + p.x;
    const Side side = g.sides[here];
    if (side.draw == 0u) return;
    float grey, near;
    const float2 off = offAbout(g.kept, int2(p), side.draw, 3, grey, near);
    const float2 lit = unpackHalf2(side.lit);
    list(p, 0u, here, 107.0 * sqrt(off.x + off.y) * lit.x * unpackHalf2(side.weight).x * pow(max(grey * lit.x + lit.y, .002), -.5833));
}

bool listedAt(uint n, out uint2 p, out Surface f, out uint time) {
    p = 0u, f = {}, time = 0u;
    if (n >= min(g.own[kCount], g.frame->list)) return false;
    const uint at = g.own[kOwnHead + 2u * n];
    p = uint2(at & 0xffffu, at >> 16);
    const Surfaces surfaces = { t.others, t.k, t.s, t.more };
    const uint which = g.own[kOwnHead + 2u * n + 1u];
    f = surfaceAt(surfaces, int2(p), which & 255u), time = which >> 8;
    return true;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwn(uint3 id : SV_DispatchThreadID) {
    t = *(MirrorTable*)g.table;
    uint2 p;
    Surface f;
    uint time;
    if (!listedAt(id.x, p, f, time)) return;
    const Asking v = askingOf(p, f);
    const Mirrors m = mirrorsOf(v.s, v.flat);
    const AroundLight c = *sky();
    for (uint i = 0; i < g.frame->own; ++i) g.more[id.x * g.frame->own + i] = rayFor(v, m, c, p, g.frame->first + time * g.frame->own + i);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csJoin(uint3 id : SV_DispatchThreadID) {
    t = *(MirrorTable*)g.table;
    uint2 p;
    Surface f;
    uint time;
    if (!listedAt(id.x, p, f, time) || time != 0u) return;
    const Asking v = askingOf(p, f);
    if (f.index == kFirstSurface) {
        // What the surface's further rays have heard, with what it shared before as so many of them as that was worth (keep counts
        // the even set four times): csOver shares both on.
        const uint here = p.y * size().x + p.x, word = g.listed[here];
        const uint first = ((word & (1u << kTimes) - 1u) - 1u) * g.frame->own, rays = ((word >> kTimes) + 1u) * g.frame->own;
        const Mirrors m = mirrorsOf(v.s, v.flat);
        const AroundLight c = *sky();
        const float3 fill = fillOf(c, v.s.normal);
        Heard h = (Heard)0;
        for (uint i = first; i < first + rays; ++i) take(h, v, m, c, fill, g.more[i], v.s.position, 1.0);
        if (h.weight <= 0.0) return;
        const Kept had = g.kept[here];
        const float mean = h.light / h.weight, by = h.weight / greyOf(h), n = .25 * unpackHalf2(had.off).y, all = 1.0 / (n + h.weight);
        const float differs = max(h.lights / h.weight - mean * mean, 0.0) * by * by, e = unpackHalf2(had.off).x;
        Kept o;
        o.other = halves((fromHalves(had.other) * n + float4(otherOf(h), mean * by) * h.weight) * all);
        o.off = packHalf2(sqrt(n * n * e * e + .25 * differs * h.weight) * all, 4.0 * (n + h.weight)), o.near = had.near;
        g.kept[here] = o;
        return;
    }
    const Heard h = gather(p, f, v, mirrorsOf(v.s, v.flat), true);
    if (h.weight > 0.0) keep(p, f.index, v, h);
}

// Over the picture: a pixel's mean with those of its surface about it, as far as a lobe looks the same way from there. After
// the study of light by paths for film (its csShineOver).
float3 placeOf(int2 p, float depth) {
    const SurfaceCamera v = *camera();
    const float2 at = float2(p) + .5;
    return v.origin + v.ahead * depth + (v.across * at.x + v.down * at.y) * (v.perspective != 0.0 ? depth : 1.0);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csOver(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    t = *(MirrorTable*)g.table;
    const uint2 all = size(), p = tileAt(group, thread);
    if (any(p >= all)) return;
    const uint here = p.y * all.x + p.x;
    const Side side = g.sides[here];
    if (side.draw == 0u) return;
    Kept* from = g.kept + (g.pass & 1u) * all.x * all.y;
    Kept o = from[here];
    const float2 own = unpackHalf2(side.weight);
    const int apart = 1 << g.pass;
    if (g.pass < g.frame->overs) {
        const SurfaceCamera v = *camera();
        const float pixel = v.perspective != 0.0 ? v.pixel * side.depth : v.pixel, lobe = g.frame->turns * own.y;
        const float3 at = placeOf(int2(p), side.depth), normal = fromOctahedral(side.normal, 16);
        const float grey = unpackHalf2(o.other.y).y;
        float about, nearest;
        const float2 off2 = offAbout(from, int2(p), side.draw, apart, about, nearest);
        const float differs = g.frame->apart * (sqrt(off2.x + off2.y) + .002 * grey + 1e-6);
        float4 other = 0.0;
        float sum = 0.0, squares = 0.0;
        float errors = 0.0, near = 0.0;
        static const float spread[3] = { .375, .25, .0625 };
        for (int y = -2; y <= 2; ++y)
            for (int x = -2; x <= 2; ++x) {
                const int2 q = int2(p) + int2(x, y) * apart;
                if (any(q < 0) || any(q >= int2(all))) continue;
                const uint j = uint(q.y) * all.x + uint(q.x);
                const Side s = g.sides[j];
                if (s.draw != side.draw) continue;
                const float3 way = placeOf(q, s.depth) - at;
                const float3 lean = fromOctahedral(s.normal, 16) - normal;
                const float turned = dot(lean, lean), off = length(way) * nearest;
                const float base = spread[abs(x)] * spread[abs(y)] * exp(-abs(dot(way, normal)) / (pixel * (.5 + .5 * float(apart)) + 1e-6) - (4.0 * turned + off * off) / (lobe * lobe));
                if (base < 1e-4) continue;
                const Kept k = from[j];
                const float count = unpackHalf2(k.off).y, e = unpackHalf2(k.off).x;
                const float4 its = fromHalves(k.other);
                const float w = base * count * exp(-abs(its.w - grey) / differs);
                other += its * w, near += asfloat(k.near) * w;
                errors += e * e * w * w, sum += w, squares += w * w / max(count, 1e-3);
            }
        if (sum > 0.0) o.other = halves(other / sum), o.near = asuint(near / sum), o.off = packHalf2(sqrt(errors) / sum, sum * sum / squares);
    }
    if (g.pass != 4u) (g.kept + (g.pass + 1u & 1u) * all.x * all.y)[here] = o;
    else keep(p, kFirstSurface, float4(fromHalves(o.other).xyz, own.x));
}
