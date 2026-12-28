// What the kernels of clear solids share (clear.slang, thrown.slang): a frame's solids, which of them a way is in, their faces, and what
// a ray meets. Who includes it has a push `g` with `frame`, `shaded` and `bodies`, and says CLEAR_SCENE, the structure of all that the view shows.
#pragma once
#define VIEW_AROUND
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "lit.slang"
#include "light/ways.slang"
#define MET_WORDS words()
#define MET_THINGS g.frame->things
#include "view3d/met.slang"

typedef DescriptorHandle<RaytracingAccelerationStructure> Things;

// In stream memory; frame.h's. After it, at places told in words from its beginning, are the view's SurfaceCamera with the lamps, the sky
// and the lobes' table as lit_step::put leaves them; the solids; and what a hit is of (met.slang).
struct ClearFrame {
    uint lit, lamps, lights;  // SurfaceCamera; how many lamps; which light what (light/reach.slang), 0: every one all
    uint sky;                 // 1: an AroundLight follows the lamps; 0: the step's even light is all there is
    uint shaped;              // 1: and after it the lobes' table
    uint things;
    uint2 casts;              // LampShares::where
    uint of;                  // a word a draw: one more than which solid it is, 0 for none; and kNoShadow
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
    uint pairs, paired;       // of engine.thrown: Pair, so many
    uint between;             // 1: only every second pixel of every second row is followed at first, and those between where they have to be; with the
                              // 2nd bit from the second column on, with the 3rd from the second row
    float straight;           // pixels: so much may the place that lies between be off,
    float large;              // and where it is enlarged by more than this, what is seen there has to be even,
    float even;               // to this share of it
    uint filters;             // 1: the view is read as wide as neighbours' ways end apart
    uint glints;              // the light from all round as it is mirrored, a GlintLight: the AroundLight, which begins as one, where the two are the same
    uint2 casting;            // the lamps that throw shadows, a bit each
    uint cells, parts;        // rays of a pair: a square of cells over the solid's disc, and each from as many squared parts of the lamp
    float3 behind;            // the flat background, as light
    uint picture;             // one more than the draw on which the camera sees a sky's picture; 0: there is none
};
struct Solid {  // what the CPU knows of one
    uint draw, triangles;
    float ior, depth;  // the length after which white light has the solid's colour
    uint rank;         // where several hold a place the one of the highest counts: the smaller one
    float middle[3], by[3];  // rays meet it drawn in about there by so much (Solids::One::drawn)
    uint round;        // with whose rays from a lamp its light goes (thrown.slang): its own, or those of the one that it stands in
};
// A point of a solid's own space as rays meet it.
float3 drawnIn(uint which, float3 p) {
    const Solid s = ((Solid*)(words() + g.frame->solids))[which];
    const float3 m = float3(s.middle[0], s.middle[1], s.middle[2]);
    return p + (m - p) * (1.0 - float3(s.by[0], s.by[1], s.by[2]));
}
// All that a way needs of one, in one read.
struct Body {
    uint* vertices;
    uint* indices;
    float3 absorbs;
    float ior;
    float width;       // of its faces' lobe, GGX's alpha; 0: polished
    uint rank, draw, round;
};
// A lamp and a solid that stands in its light: rays go from the one to the disc that the other fills as the lamp sees it.
struct Pair {
    float3 middle;
    float radius;
    uint which, lamp;
    float share;       // of the light that is stopped there: less than all of it by one that fades
    uint pad;
};

uint* words() { return (uint*)g.frame; }
SurfaceCamera* camera() { return (SurfaceCamera*)(words() + g.frame->lit); }
Lamp* lamps() { return (Lamp*)(camera() + 1); }
AroundLight* sky() { return (AroundLight*)(lamps() + g.frame->lamps); }
GlintLight* glints() { return (GlintLight*)(words() + g.frame->glints); }
// Whether what is mirrored of it is another light than the matte parts'; else the record is no longer than an AroundLight.
bool mirrorsAnother() { return glints() != (GlintLight*)sky(); }
uint2 size() { return uint2(camera()->width, camera()->height); }
uint pixelOf(int2 p) { return uint(p.y) * size().x + uint(p.x); }
static const uint kNoShadow = 1u << 16;  // it keeps no lamp's light out
uint solidOf(uint draw) { return ((words() + g.frame->of)[draw] & 0xffffu) - 1u; }  // ~0: it isn't clear
float bright(float3 c) { return dot(c, float3(0.2627, 0.678, 0.0593)); }
uint mixed(uint v) { const uint s = v * 747796405u + 2891336453u, w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u; return (w >> 22u) ^ w; }
float unit(uint v) { return float(v >> 8) * (1.0 / 16777216.0); }
uint2 lampsFor(uint draw) { return g.frame->lights != 0u ? lampsThatLight(words() + g.frame->lights, draw) : uint2(~0u); }

// ---- the solids ------------------------------------------------------------------------------------------------------------

static const float kPolished = 0.00201;
[shader("compute")]
[numthreads(16, 1, 1)]
void csBodies(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.frame->count) return;
    const Solid s = ((Solid*)(words() + g.frame->solids))[t.x];
    const Chunk chunk = chunkOf(SHADED, (words() + g.frame->things)[kThing * s.draw]);
    const Mesh mesh = ((Mesh*)(SHADED + 1))[chunk.mesh];
    const Look look = lookOf(chunk);
    Body o;
    o.vertices = mesh.vertices, o.indices = mesh.indices + chunk.indices;
    o.absorbs = -log(clamp(look.base.rgb, 1e-4, 1.0)) / max(s.depth, 1e-9);
    const float width = look.emission.w * look.emission.w;
    o.ior = s.ior, o.width = width <= kPolished ? 0.0 : width, o.rank = s.rank, o.draw = s.draw, o.round = s.round;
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
    q.TraceRayInline(CLEAR_SCENE, RAY_FLAG_NONE, moment, r);
    q.Proceed();
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return o;
    o.far = q.CommittedRayT(), o.draw = q.CommittedInstanceID(), o.triangle = q.CommittedPrimitiveIndex(), o.corner = q.CommittedTriangleBarycentrics(), o.placed = q.CommittedObjectToWorld3x4(), o.instance = q.CommittedInstanceIndex();
    const uint geometry = q.CommittedGeometryIndex();
    if (geometry != 0u) { uint* things = words() + g.frame->things; o.draw = things[things[kThing * o.draw + 2u] + geometry - 1u]; }
    return o;
}
// A pixel's place may lie a little past the edge of the triangle that the pixel shows. On that one's plane it is under the next face where the two make a
// hollow, and what is mirrored there would begin inside. So the eye asks again what is there. False: nothing of this solid.
bool asSeen(inout Face s, uint which, uint moment) {
    const SurfaceCamera eye = *camera();
    const float3 to = s.at - eye.origin, way = normalize(eye.perspective != 0.0 ? to : eye.ahead);
    const float far = dot(to, way);
    const Hit h = firstOn(s.at - way * far, way, 0.98 * far, 1.02 * far, moment);
    if (h.far >= 1e9 || solidOf(h.draw) != which) return false;
    s = faceOf(g.bodies[which], h.triangle, h.corner, h.placed, -way);
    return true;
}
