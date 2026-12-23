// What every kernel of the shadows shares: a frame's lamps and their points, a surface's place, and one ray.
#pragma once
#include "../view3d/surfaces.slang"

// A lamp that casts; shadows.h's CastLamp.
struct CastLamp {
    float3 at;      // a rectangle's middle
    uint kind;
    float3 u;       // its two axes, of unit length, and the half sizes along them; of a sun, any two across its direction
    float halfU;    // and the tangent of half its width
    float3 v;
    float halfV;
    float3 away;    // the way its light goes, of unit length
    float pad;
};
static const uint kCastSun = 0u, kCastRectangle = 1u, kCastTwoSided = 2u;

// Where a ray goes: a place on the lamp in half sizes, one in the pixel from its middle, a moment of the shutter.
struct CastPoint {
    float2 lamp, pixel;
    float moment;
    float pad0, pad1, pad2;
};
static const uint kMoments = 8u;       // of the shutter: rays::kMoments
static const uint kNodeLamps = 3u;     // the most of one node
static const uint kPoints = 256u;

// A node's values, in stream memory; shadows.h's Frame. After it a float for each draw, what it lets through, where some
// caster is translucent.
struct ShadowFrame {
    SurfaceCamera camera;
    uint lamps;    // how many
    uint rays;     // of a surface, for each lamp, shared with neighbours; 2 or 4
    uint own;      // of a surface that asks for itself
    uint mask;     // the moments that show what this view shows
    uint room;     // records of the pixels' other surfaces
    uint list;     // surfaces that may ask for themselves
    uint turning;  // whether the lamps differ from moment to moment
    uint solid;    // whether anything opaque casts, where something translucent does
    float3 glassLo; // what everything translucent that casts lies within
    uint apart;     // how many rays of a surface ask what is translucent, where that is asked apart from what is opaque; 0:
                    // every ray that nothing opaque ends does
    float3 glassHi;
    float pad1;
    CastLamp lamp[kNodeLamps * kMoments];
    CastPoint point[2][kPoints];  // for a sun, over a disc; for a rectangle
};

// A surface's point, as rays leave it.
struct Spot {
    float3 at, flat, normal;  // the last as answering() has it
    float depth;
    float3 across, down;  // the pixel's two sides on the surface's plane
};
float3 sight(SurfaceCamera c, float2 px) {  // the way of a line of sight for each unit of depth
    return c.perspective != 0.0 ? c.ahead + c.across * px.x + c.down * px.y : c.ahead;
}
// At grazing angles the pixel's strip on the surface has no end: 1 / .06 of the pixel is the longest.
void sides(SurfaceCamera c, float3 way, float depth, float3 flat, out float3 across, out float3 down) {
    const float scale = c.perspective != 0.0 ? depth : 1.0;
    const float into = 1.0 / min(dot(way, flat), -.06 * length(way));
    across = c.across * scale, down = c.down * scale;
    across -= way * (dot(across, flat) * into);
    down -= way * (dot(down, flat) * into);
}
// The normal that says which lamps, and which points of them, can light the surface, and by how much: here alone. A surface
// whose material bends its normal after these passes must have its flat one, or a lamp that the bent one faces would be
// taken as skipped, which is to say as arriving whole.
float3 answering(Surface s) { return s.normal; }
Spot spotOf(ShadowFrame* f, uint2 p, Surface s) {
    const SurfaceCamera c = f->camera;
    const float2 px = float2(p) + s.place;
    const float3 way = sight(c, px);
    Spot o;
    o.at = c.origin + way * s.depth;
    if (c.perspective == 0.0) o.at += c.across * px.x + c.down * px.y;
    o.flat = s.flat, o.normal = answering(s), o.depth = s.depth;
    sides(c, way, s.depth, s.flat, o.across, o.down);
    return o;
}

// Whether any of the lamp can light the surface.
bool faces(CastLamp l, Spot s) {
    if (l.kind == kCastSun) return dot(l.away, s.normal) < max(l.halfU, l.halfV);
    const float3 d = l.at - s.at;
    return dot(d, s.normal) + abs(dot(l.u, s.normal)) * l.halfU + abs(dot(l.v, s.normal)) * l.halfV > 0.0 &&
           (l.kind == kCastTwoSided || dot(d, l.away) < 0.0);
}
// Towards a point of the lamp: the direction, the distance, and the weight of its light on the surface.
float3 towards(CastLamp l, float3 from, float2 on, float3 normal, out float far, out float weight) {
    const float3 aside = l.u * (on.x * l.halfU) + l.v * (on.y * l.halfV);
    if (l.kind == kCastSun) {
        const float3 d = normalize(aside - l.away);
        far = 1e6;
        weight = max(dot(normal, d), 0.0);
        return d;
    }
    float3 d = l.at + aside - from;
    const float square = dot(d, d);
    far = sqrt(square);
    d /= far;
    const float leaves = -dot(l.away, d);
    weight = max(dot(normal, d), 0.0) * (l.kind == kCastTwoSided ? abs(leaves) : max(leaves, 0.0)) / square;
    return d;
}

typedef DescriptorHandle<RaytracingAccelerationStructure> CastScene;
RayDesc rayOf(float3 from, float3 way, float far) {
    RayDesc r;
    r.Origin = from;
    r.Direction = way;
    r.TMin = 0.0;
    r.TMax = far;
    return r;
}
// Whether anything opaque stands in a way, and how far off the nearest does: the nearest and not any, so that an edge's
// width does not hang on how the structure is laid out.
bool stopped(CastScene scene, float3 from, float3 way, float far, uint mask, inout float hit) {
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, mask, rayOf(from, way, far));
    q.Proceed();
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return false;
    hit = q.CommittedRayT();
    return true;
}
// How much of the light on a way what is translucent lets by, whatever the order; it counts by the farthest that the way
// meets. Those things lie in a scene of their own (rays::Scenes). Most ways pass by them all, and asking costs as much as
// the other scene did: so their box first.
float letBy(CastScene glass, ShadowFrame* f, float3 from, float3 way, float far, uint mask, inout float hit) {
    float through = 1.0;
#ifdef GLASS
    const float3 slope = select(abs(way) < 1e-12, float3(1e-12), way);
    const float3 a = (f->glassLo - from) / slope, b = (f->glassHi - from) / slope, near = min(a, b), beyond = max(a, b);
    if (max(max(near.x, near.y), max(near.z, 0.0)) > min(min(beyond.x, beyond.y), min(beyond.z, far))) return 1.0;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(glass, RAY_FLAG_NONE, mask, rayOf(from, way, far));
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            through *= ((float*)(f + 1))[q.CandidateInstanceID()];
            hit = max(hit, q.CandidateTriangleRayT());
        }
#endif
    return through;
}

// What a surface's rays to a lamp have found.
struct Asked {
    float arrived, sent;  // light, of what could arrive
    float width, met;     // the widths of the edges of what stood in the way, added up, and of how many rays
};
uint momentOf(CastPoint a) { return min(uint(a.moment * float(kMoments)), kMoments - 1u); }
CastLamp lampAt(ShadowFrame* f, uint lamp, CastPoint a) { return f->lamp[f->turning != 0u ? kNodeLamps * momentOf(a) + lamp : lamp]; }
// Which of the two scenes a ray asks.
enum Asks { Both, Opaque, Glass };
// `mask`: the moments whose things the ray can meet; the view's own, or that of the moment that `a` falls in.
void ask<let what : Asks = Asks::Both>(CastScene scene, CastScene glass, ShadowFrame* f, uint lamp, Spot s, CastPoint a, uint mask, inout Asked o) {
    const CastLamp l = lampAt(f, lamp, a);
    const float3 at = s.at + s.across * a.pixel.x + s.down * a.pixel.y;
    float far, weight;
    const float3 way = towards(l, at, a.lamp, s.normal, far, weight);
    if (weight <= 0.0) return;
    // Off the surface along the triangle's own normal, by 0.5 mm and what a depth's last bits are worth.
    const float3 from = at + s.flat * (5e-4 + s.depth * 1e-4);
    float hit = 0.0, v = 1.0;
    bool opaque = what != Asks::Glass;
#ifdef GLASS
    opaque = opaque && f->solid != 0u;
#endif
    if (opaque && stopped(scene, from, way, far - .001, mask, hit)) v = 0.0;
    else if (what != Asks::Opaque) v = letBy(glass, f, from, way, far - .001, mask, hit);
    o.arrived += weight * v;
    o.sent += weight;
    if (hit > 0.0) {
        o.width += 2.0 * hit * max(l.halfU, l.halfV) * (l.kind == kCastSun ? 1.0 : 1.0 / max(far - hit, .05));
        o.met += 1.0;
    }
}
// Point k of the pattern, or the next of its run that the surface can see: a lamp half under a surface's horizon leaves
// some pixels no point of their own, and "nothing asked" must not count as light.
CastPoint pointFor(ShadowFrame* f, uint lamp, Spot s, uint k) {
    const uint table = f->lamp[lamp].kind == kCastSun ? 0u : 1u;
    CastPoint a = f->point[table][k];
    for (uint q = 1; q < 16; ++q) {
        float far, weight;
        towards(lampAt(f, lamp, a), s.at, a.lamp, s.normal, far, weight);
        if (weight > 0.0) return a;
        a = f->point[table][(k & ~63u) | (k + q * 37u & 63u)];
    }
    return a;
}
