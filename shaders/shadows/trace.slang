// What every kernel of the shadows shares: a frame's lamps and their points, a surface's place, and one ray.
#pragma once
#include "../view3d/surfaces.slang"
#include "../view3d/copied.slang"
#include "../rays/let_by.slang"
#include "../rays/nearest.slang"

// A lamp that casts; shadows.h's CastLamp.
struct CastLamp {
    float3 at;      // a rectangle's middle
    uint kind;
    float3 u;       // its two axes, of unit length, and the half sizes along them; of a sun, any two across its direction
    float halfU;    // and the tangent of half its width
    float3 v;
    float halfV;
    float3 away;    // the way its light goes, of unit length
    uint inside;    // of a lamp that stands in a thing (ShadowFrame::insides): its bit there; 0: all that casts is in its way
};
// A ball has its middle in `at`, any way across `away` in `u`, its radius in both half sizes, and in `v`'s x twice the sine of
// a quarter of its cone's opening, over 2 where it has none.
static const uint kCastSun = 0u, kCastRectangle = 1u, kCastTwoSided = 2u, kCastBall = 3u;
uint pointsFor(CastLamp l) { return l.kind == kCastSun || l.kind == kCastBall ? 0u : 1u; }  // which of ShadowFrame's two sets

// Where a ray goes: a place on the lamp in half sizes, one in the pixel from its middle, a moment of the shutter.
struct CastPoint {
    float2 lamp, pixel;
    float moment;
    float pad0, pad1, pad2;
};
static const uint kMoments = 8u;       // of the shutter: rays::kMoments
static const uint kNodeLamps = 3u;     // the most of one node
static const uint kPoints = 256u;
// The heads of a node's two lists: of tiles, of which the dispatches' arguments come first and, from kTurn on, how many of
// the surfaces that ask for themselves are taken, of either sort; and of those surfaces, for each sort at 0 and at
// kOwnThrough its dispatch's arguments and their count, the most of `rest` that any pixel names, the room for surfaces and
// for that, and what was asked, for who measures: the five lists' tiles, and the lamps that surfaces ask for themselves.
static const uint kTileHead = 32u, kTurn = 24u, kOwnHead = 24u, kOwnThrough = 16u, kOwnCount = 3u, kOwnRest = 4u, kOwnGiven = 6u, kOwnSaid = 8u;

// A node's values, in stream memory; frame.h's Frame. After it, in GLASS, view3d::Takes (let_by.slang): a word for each draw; and
// from `moves` on, in MOVES, a uint4 whose x is how many things move, for each of them and each moment the three rows that
// take a point of it from where this view shows it to where it is then, and by view3d::chunk_draws' chunks which of them a
// surface is of, from 1, or 0. With the upper bit it is of a thing that changes its shape: which way its places go is not
// here, so it is asked about as it stands where the view shows it, at the one moment that the uint4's y names. Where copies
// move or change their shape, theirs is kCopied, and CopiedPlaces lies as many bytes past the uint4 as its z says; the includer has `copies()`,
// the product of engine.copies.
//
// MOVES: things move in the shutter, and what is asked for is the mean over it. A ray then is of its point's moment: it
// starts where the surface is at that time, and meets things where they are. Else every ray is of all the view's moments.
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
    uint moves;     // bytes from here to what moves
    uint sheer;     // whether anything translucent casts: 1; and 2 more where some of it moves in the shutter
    uint reach;     // bytes from here to view3d::chunk_draws' words with, in the place of a draw's number, which of the node's
                    // lamps light it, a bit each; 0: all of them everything. In MANY to the ManyLamps, which has the lamps then
    uint insides;   // bytes from here to a word for each draw, whose bits are of the lamps that it isn't in the way of; 0: none
    uint answers;   // bytes from here to view3d::chunk_draws' words, but of each chunk whether its draw answers light by colours of
                    // its own (scene::answers_light); 0 where none does. In MANY its ManyThing says so
    uint starts;    // bytes from here to view3d::chunk_starts' words, or 0: a pixel says it everywhere
    uint owns;      // to view3d::chunk_draws' words, where some surface is a sheet that light goes through; 0: none is. In MANY
                    // the ManyLamps has them
    uint every;     // what those say of a copy: the number of draws
    uint pad0;
    CastLamp lamp[kNodeLamps * kMoments];
    CastPoint point[2][kPoints];  // for a sun or a ball, over a disc; for a rectangle
};
#ifdef MANY
#include "many.slang"
#endif
CastLamp castLamp(ShadowFrame* f, uint moment, uint lamp) {
    const uint at = f->turning != 0u ? moment : 0u;
#ifdef MANY
    return ((CastLamp*)(manyOf(f) + 1))[at * f->lamps + lamp];
#else
    return f->lamp[kNodeLamps * at + lamp];
#endif
}

static const uint kCopied = 1u << 30;
#ifdef MOVES
uint* copies();
CopiedPlaces* placesOf(ShadowFrame* f) {
    uint4* moves = (uint4*)(uint64_t(f) + uint64_t(f->moves));
    return (CopiedPlaces*)(uint64_t(moves) + uint64_t(moves->z));
}
#endif
// Whether the frame has a thin sheet that light goes through (Surface.sheet): false leaves out of a pipeline all that asks from its
// other side (frame.h, by_sheets).
[SpecializationConstant] const bool kSheets = true;
// A surface's point, as rays leave it.
struct Spot {
    float3 at, flat, normal;  // the last as answering() has it
    float off;            // how far from the surface its rays begin: past what the bits of its place are worth
    float3 lift;          // and the way there
    float past;           // and how far on its other side
    float3 across, down;  // the pixel's two sides on the surface's plane
    Within within;        // and how much of them is its own
    bool both;            // it is asked about a lamp behind it, too, as seen from there: a sheet, or what a shader may light so
    uint own;             // of a thin sheet that light goes through 1 + its draw, or kOfCopies; else 0
    float3 start(float2 pixel) {  // of a ray from a place in the pixel, before its lift
        const float2 o = within.at(pixel);
        return at + across * o.x + down * o.y;
    }
    // Where the ray from there, `from`, begins, on that side of the surface.
    // What a shader lights so may be a leaf with two sides, which are gone through.
    float3 leaves(float3 from, float side) { return side > 0.0 ? from + lift : own != 0u ? from - flat * past : from - lift; }
#ifdef MOVES
    uint mover;           // from 1; 0: it stands still; from kCopied on: a copy
    uint only;            // the one moment that all of its rays are of, or kMoments
#endif
};
// The normal that says which lamps, and which points of them, can light the surface, and by how much: here alone. A surface
// whose material bends its normal after these passes must have its flat one, or a lamp that the bent one faces would be
// taken as skipped, which is to say as arriving whole.
float3 answering(Surface s) { return s.normal; }
// Of a frame that has some.
#ifdef MANY
bool answersLight(ShadowFrame* f, Surface s) { return (thingOf(f, s.triangle).tint >> 8 & 1u) != 0u; }
#else
bool answersLight(ShadowFrame* f, Surface s) { return surfaceDraw((uint*)(uint64_t(f) + uint64_t(f->answers)), s) != 0u; }
#endif
uint ownOf(ShadowFrame* f, Surface s) {
#ifdef MANY
    const uint draw = drawIn((uint*)(uint64_t(f) + uint64_t(manyOf(f)->chunks)), s.triangle);
#else
    const uint draw = surfaceDraw((uint*)(uint64_t(f) + uint64_t(f->owns)), s);
#endif
    return draw == f->every ? kOfCopies : 1u + draw;
}
Spot spotOf(ShadowFrame* f, uint2 p, Surface s) {
    const SurfaceCamera c = f->camera;
    const float2 px = float2(p) + s.place;
    const Start from = startOf(c, px, s, answering(s), f->starts == 0u ? 0.0 : asfloat(surfaceDraw((uint*)(uint64_t(f) + uint64_t(f->starts)), s)));
    Spot o;
    o.at = from.at, o.flat = from.flat, o.normal = from.normal, o.off = from.off, o.lift = from.lift, o.past = from.past;
    o.across = from.across, o.down = from.down, o.within = from.within;
    o.own = kSheets && s.sheet ? ownOf(f, s) : 0u, o.both = kSheets && s.sheet || f->answers != 0u && answersLight(f, s);
#ifdef MOVES
    uint4* moves = (uint4*)(uint64_t(f) + uint64_t(f->moves));
    uint whose = surfaceDraw((uint*)(moves + 1u + 3u * kMoments * moves->x), s);
    if (whose == kCopied) {
        CopiedPlaces* places = placesOf(f);
        const uint copy = copyOf(copies(), places, s.triangle);
        const uint word = copyAt(copies(), places->now, copy)->word;
        whose = (word & kCopyBends) != 0u ? 1u << 31 : (word & kCopyMoves) != 0u ? kCopied | copy : 0u;
    }
    const bool shapes = (whose >> 31) != 0u;
    o.mover = shapes ? 0u : whose, o.only = shapes ? moves->y : kMoments;
#endif
    return o;
}
float3 turned(float4 rows[3], float3 v) { return float3(dot(rows[0].xyz, v), dot(rows[1].xyz, v), dot(rows[2].xyz, v)); }
// The surface's point as it is at a moment of the shutter.
Spot spotThen(ShadowFrame* f, Spot s, uint moment) {
#ifdef MOVES
    if (s.mover != 0u) {
        float4 rows[3];
        if (s.mover >= kCopied) {
            CopiedPlaces* places = placesOf(f);
            if (!copyCarried(copies(), places, s.mover & ~kCopied, moment, rows)) return s;
        } else {
            float4* at = (float4*)(uint64_t(f) + uint64_t(f->moves)) + 1u + 3u * (kMoments * (s.mover - 1u) + moment);
            rows[0] = at[0], rows[1] = at[1], rows[2] = at[2];
        }
        s.at = turned(rows, s.at) + float3(rows[0].w, rows[1].w, rows[2].w);
        s.across = turned(rows, s.across), s.down = turned(rows, s.down);
        // Normals by the inverse's transpose, without its scale.
        const float3 x = cross(rows[1].xyz, rows[2].xyz), y = cross(rows[2].xyz, rows[0].xyz), z = cross(rows[0].xyz, rows[1].xyz);
        const float side = dot(rows[0].xyz, x) < 0.0 ? -1.0 : 1.0;
        const float3 flat = float3(dot(x, s.flat), dot(y, s.flat), dot(z, s.flat)) * side;
        const float3 normal = float3(dot(x, s.normal), dot(y, s.normal), dot(z, s.normal)) * side;
        if (dot(flat, flat) > 0.0) s.flat = normalize(flat), s.normal = normalize(normal);
        const float3 lift = turned(rows, s.lift);
        s.past *= length(lift) / max(length(s.lift), 1e-30), s.lift = lift;
    }
#endif
    return s;
}

// 1; or -1 for a surface that is asked from behind of a lamp that stands there: its normals are turned over.
// A closed thing's far side then finds that thing itself in the way.
float sideTo(CastLamp l, Spot s) {
    return s.both && dot(l.kind == kCastSun ? -l.away : l.at - s.at, s.normal) < 0.0 ? -1.0 : 1.0;
}
// Whether any of the lamp can light the surface.
bool faces(CastLamp l, Spot s) {
    if (s.both) return l.kind != kCastRectangle || dot(l.at - s.at, l.away) < 0.0;
    if (l.kind == kCastSun) return dot(l.away, s.normal) < max(l.halfU, l.halfV);
    const float3 d = l.at - s.at;
    if (l.kind == kCastBall) {
        if (dot(d, s.normal) <= -l.halfU) return false;
        // Beyond the rim of its cone by the pixels that the filter reaches over: one that is not asked counts as lit.
        const float one = rsqrt(max(dot(d, d), 1e-30));
        const float3 off = d * one + l.away;
        return length(off) <= l.v.x + 5.0 * one * sqrt(max(dot(s.across, s.across), dot(s.down, s.down)));
    }
    return dot(d, s.normal) + abs(dot(l.u, s.normal)) * l.halfU + abs(dot(l.v, s.normal)) * l.halfV > 0.0 &&
           (l.kind == kCastTwoSided || dot(d, l.away) < 0.0);
}
// A panel's point `on`, from -1 to 1 each way, spread evenly by the angle that the panel is seen under and not over its
// area: from near it most of its light comes from a small part, and points spread over all of it say little of that part,
// and too little on the whole; and a share of two rays that weigh so differently is wrong on average, not only by chance.
// `middle`: the panel's, in its own axes with the surface at 0. Returned: the point in the same axes, and the angle, or 0
// where it is too small for the arithmetic. (Urena, Fajardo, King: "An Area-Preserving Parametrization for Spherical
// Rectangles", 2013.)
static const float kLarge = .2;  // half a panel, of its distance: beyond that a point is as good as another
float3 byAngle(float3 middle, float2 half, float2 on, out float angle) {
    const float2 low = middle.xy - half, high = middle.xy + half;
    const float z = abs(middle.z), square = z * z;
    const float2 lows = low / sqrt(low * low + square), highs = high / sqrt(high * high + square);
    const float a = acos(lows.y * highs.x) + acos(-highs.x * highs.y) - 6.28318531, b = acos(highs.y * lows.x) + acos(-lows.x * lows.y);
    angle = a + b;
    if (!(angle > 1e-3)) {
        angle = 0.0;
        return 0.0;
    }
    const float2 u = on * .5 + .5;
    const float turn = u.x * a + (u.x - 1.0) * b, f = (highs.y + cos(turn) * lows.y) / -sin(turn);
    const float c = min(1.0 / sqrt(f * f + lows.y * lows.y), .9999999);
    const float x = clamp((f < 0.0 ? -c : c) * z / sqrt(1.0 - c * c), low.x, high.x);
    const float away = x * x + square;
    const float h0 = low.y / sqrt(away + low.y * low.y), h1 = high.y / sqrt(away + high.y * high.y), h = lerp(h0, h1, u.y);
    return float3(x, h * h < .999999 ? clamp(h * sqrt(away / (1.0 - h * h)), low.y, high.y) : (h < 0.0 ? low.y : high.y), middle.z);
}
// A point of a round lamp that the surface's horizon cuts, moved into what is above it, which begins at `from` of its radius along
// `rise`: points that say nothing would leave some pixels without one. `share` is what the points there stand for of its area.
float2 aboveHorizon(float2 on, float from, float2 rise, inout float share) {
    if (!(from > -1.0 && from < 1.0)) return on;
    const float2 up = normalize(rise), along = float2(-up.y, up.x);
    const float x = clamp(dot(on, up), -1.0, 1.0), at = lerp(from, 1.0, x * .5 + .5);
    const float narrows = sqrt(max(1.0 - at * at, 0.0) / max(1.0 - x * x, 1e-6));
    share *= (1.0 - from) * .5 * narrows;
    return up * at + along * (dot(on, along) * narrows);
}
// Towards a point of the lamp: the direction, the distance, and the weight of its light on the surface.
float3 towards(CastLamp l, float3 from, float2 on, float3 normal, out float far, out float weight) {
    if (l.kind == kCastSun) {
        const float2 rise = float2(dot(l.u, normal) * l.halfU, dot(l.v, normal) * l.halfV);
        float share = 1.0;
        on = aboveHorizon(on, dot(l.away, normal) / max(length(rise), 1e-12), rise, share);
        const float3 d = normalize(l.u * (on.x * l.halfU) + l.v * (on.y * l.halfV) - l.away);
        far = 1e6;
        weight = max(dot(normal, d), 0.0) * share;
        return d;
    }
    if (l.kind == kCastBall) {
        // The ways to the part of it that is seen, evenly by their angle: a disc of them about the way to its middle.
        const float3 to = l.at - from;
        const float real2 = max(dot(to, to), 1e-30), one = rsqrt(real2), square = max(real2, l.halfU * l.halfU * 1.0001);
        const float s2 = max(l.halfU * l.halfU / square, 1e-10), chord2 = 2.0 * s2 / (1.0 + sqrt(1.0 - s2));
        const float3 mid = to * one, w = cross(l.away, l.u);
        // Any two ways across it that turn only slowly from place to place: by the lamp's own, with the one place where
        // they can't behind it.
        const float x = dot(mid, l.u), y = dot(mid, w), z = -dot(mid, l.away), a = 1.0 / max(1.0 + z, 1e-6), b = -x * y * a;
        const float3 across = l.u * (1.0 - x * x * a) + w * b + l.away * x, down = l.u * b + w * (1.0 - y * y * a) + l.away * y;
        // Its rim is where the horizon cuts the most of one whose middle is below, and its middle of one whose middle is above.
        const float high = dot(mid, normal), rim = high > 0.0 ? 1.0 : (1.0 - 0.5 * chord2) / sqrt(1.0 - 0.25 * chord2);
        const float2 rise = float2(dot(across, normal), dot(down, normal));
        float share = 1.0;
        on = aboveHorizon(on, -high * rim / max(length(rise) * sqrt(chord2), 1e-12), rise, share);
        const float out2 = dot(on, on);
        const float less = 0.5 * out2 * chord2, aside = sqrt(chord2 * max(1.0 - 0.25 * out2 * chord2, 0.0));
        const float3 d = mid * (1.0 - less) + (across * on.x + down * on.y) * aside;
        const float away = sqrt(square);
        far = max(away * (1.0 - less) - sqrt(max(l.halfU * l.halfU - square * out2 * aside * aside, 0.0)), 0.0);
        weight = max(dot(normal, d), 0.0) / square * share;
        return d;
    }
    // Of a panel that the surface's horizon cuts, the least rectangle that holds what is above it: points that say nothing
    // would leave their work to the few that do, the same few over the whole picture.
    float2 half = float2(l.halfU, l.halfV);
    float3 to = l.at - from;
    const float2 rise = half * float2(dot(l.u, normal), dot(l.v, normal));
    const float2 cut = -(dot(to, normal) + abs(rise.yx)) / rise;
    const float2 first = select(rise > 0.0, max(cut, -1.0), -1.0), last = select(rise < 0.0, min(cut, 1.0), 1.0);
    if (all(first < last)) {
        const float2 at = (first + last) * .5 * half;
        to += l.u * at.x + l.v * at.y;
        half *= (last - first) * .5;
    }
    const float3 middle = float3(dot(to, l.u), dot(to, l.v), dot(to, l.away));
    const float3 past = float3(max(abs(middle.xy) - half, 0.0), middle.z);
    if (max(half.x, half.y) > kLarge * length(past)) {
        float angle;
        const float3 p = byAngle(middle, half, on, angle);
        if (angle > 0.0) {
            far = max(length(p), 1e-12);
            const float3 d = (l.u * p.x + l.v * p.y + l.away * p.z) / far;
            weight = l.kind == kCastTwoSided || p.z < 0.0 ? max(dot(normal, d), 0.0) * angle : 0.0;
            return d;
        }
    }
    float3 d = to + l.u * (on.x * half.x) + l.v * (on.y * half.y);
    const float square = dot(d, d);
    far = sqrt(square);
    d /= far;
    const float leaves = -dot(l.away, d);
    weight = max(dot(normal, d), 0.0) * (l.kind == kCastTwoSided ? abs(leaves) : max(leaves, 0.0)) / square * (4.0 * half.x * half.y);
    return d;
}

RayDesc rayOf(float3 from, float3 way, float far, float begin = 0.0) {
    RayDesc r;
    r.Origin = from;
    r.Direction = way;
    r.TMin = begin;
    r.TMax = far;
    return r;
}
// Whether a draw is not in the way of the lamp whose bit is `inside`. It is never in a structure with others (rays::Casters).
bool standsIn(ShadowFrame* f, uint inside, uint draw) {
#ifdef MANY
    return hasLamp(((uint2*)(uint64_t(f) + uint64_t(f->insides)))[draw], inside - 1u);  // 1 + its place there
#else
    return (((uint*)(uint64_t(f) + uint64_t(f->insides)))[draw] & inside) != 0u;
#endif
}
// Whether anything opaque stands in a way, and how far off the nearest does: the nearest and not any, so that an edge's
// width does not hang on how the structure is laid out. Where no width is asked for, not `near`, any is enough.
// `inside`: what the lamp stands in is gone through. `begin`: from where on in its way it looks, here and below.
bool stopped<let near : bool>(CastScene scene, ShadowFrame* f, uint inside, float3 from, float3 way, float far, uint mask, inout float hit, float begin = 0.0) {
    const float end = max(far, 0.0);
    if (!(begin <= end)) return false;
    __target_switch {
    case metal:
        if (inside == 0u) {
            const float at = nearest<!near>(scene, rayOf(from, way, end, begin), mask);
            if (at < 0.0) return false;
            hit = at;
            return true;
        }
        for (uint through = 0; through < 64; ++through) {
            const Thing met = nearestThing(scene, from, way, begin, end, mask);
            if (met.at < 0.0) return false;
            if (met.geometry != 0u || !standsIn(f, inside, met.instance)) {
                hit = met.at;
                return true;
            }
            begin = asfloat(asuint(met.at) + 2u);
            if (!(begin < end)) return false;
        }
        return false;
    default:
    {
        RayDesc r = rayOf(from, way, end, begin);
        for (uint through = 0; through < 64; ++through) {
            RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
            q.TraceRayInline(scene, near || inside != 0u ? RAY_FLAG_NONE : RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, mask, r);
            q.Proceed();
            if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return false;
            hit = q.CommittedRayT();
            if (inside == 0u || q.CommittedGeometryIndex() != 0u || !standsIn(f, inside, q.CommittedInstanceID())) return true;
            r.TMin = asfloat(asuint(hit) + 2u);
            hit = 0.0;
            if (!(r.TMin < r.TMax)) return false;
        }
        return false;
    }
    }
}
// Whether the o-th of a list that csOwn works through adds a group of 64 threads to its dispatch: a thread for each of the
// first, which are too few to fill the device, and then one for every four, so that each takes several in turn.
bool opensGroup(uint o) { return (o & (o < 32768u ? 63u : 255u)) == 0u; }

// Whether a way comes by the box about what is translucent.
bool nearGlass(ShadowFrame* f, float3 from, float3 way, float far) {
    const float3 slope = select(abs(way) < 1e-12, float3(1e-12), way);
    const float3 a = (f->glassLo - from) / slope, b = (f->glassHi - from) / slope, near = min(a, b), beyond = max(a, b);
    return max(max(near.x, near.y), max(near.z, 0.0)) <= min(min(beyond.x, beyond.y), min(beyond.z, far));
}
// Whether it meets any of that: the query stops at the first triangle that is not opaque, and all of that scene are not.
bool meetsGlass(CastScene glass, float3 from, float3 way, float far, uint mask, float begin) {
    if (!(begin <= far)) return false;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(glass, RAY_FLAG_NONE, mask, rayOf(from, way, far, begin));
    return q.Proceed();
}

// How much of the light on a way what is translucent lets by, whatever the order; it counts by the farthest that the way
// meets, or where one of them ends it by the nearest such. Those things, and those with holes, lie in a scene of their own
// (rays::Scenes). Most ways pass by them all, and asking costs as much as the other scene did: so their box first.
// `wide`: how far the rays that share an answer are apart where they begin, and how much more at each metre.
float letBy(CastScene glass, ShadowFrame* f, uint inside, float3 from, float3 way, float far, uint mask, float2 wide, inout float hit, float begin = 0.0) {
#ifdef GLASS
    uint took = 0u;
    if (!nearGlass(f, from, way, far) || !(begin <= far)) return 1.0;
    float last = 0.0;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(glass, RAY_FLAG_NONE, mask, rayOf(from, way, far, begin));
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            const float t = q.CandidateTriangleRayT();
            const uint draw = q.CandidateInstanceID() + q.CandidateGeometryIndex();
            uint takes = ((uint*)(f + 1))[draw];
            if (inside != 0u && standsIn(f, inside, draw)) continue;
            if (imaged(takes)) takes = takenAt(uint64_t(f), takes, q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + t * q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), wide.x + wide.y * t);
            if (takes == 0u) continue;
            if (takes >= kTakesAll) {
                q.CommitNonOpaqueTriangleHit();
                continue;
            }
            took = min(took + takes, kTakesAll);
            last = max(last, t);
        }
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
        hit = max(hit, q.CommittedRayT());
        return 0.0;
    }
    hit = max(hit, last);
    return lets(took);
#else
    return 1.0;
#endif
}

#ifdef GLASS
// The same of clear glass alone, whose draws' words all say what they take.
float letByClear(CastScene glass, ShadowFrame* f, uint inside, float3 from, float3 way, float far, uint mask, inout float hit, float begin = 0.0) {
    if (!nearGlass(f, from, way, far) || !(begin <= far)) return 1.0;
    uint took = 0u;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(glass, RAY_FLAG_NONE, mask, rayOf(from, way, far, begin));
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            const uint draw = q.CandidateInstanceID() + q.CandidateGeometryIndex();
            if (inside != 0u && standsIn(f, inside, draw)) continue;
            took += ((uint*)(f + 1))[draw], hit = max(hit, q.CandidateTriangleRayT());
        }
    return lets(min(took, kTakesAll));
}
#endif

// Where a mesh of few sides is shaded smooth, triangles near the line where the light ends still face the lamp by their
// normals and no longer by themselves. A ray from one would go into the mesh, and the line would be drawn along the sides:
// it goes along the triangle instead, over what falls away from it.
float3 above(float3 way, float3 flat) {
    const float over = dot(way, flat);
    return over < 0.0 ? normalize(way - flat * over) : way;
}

// How wide the edge is that a thing so far off casts, for each metre of the lamp's half size.
float edgeEach(CastLamp l, float hit, float far) {
    const float end = l.kind == kCastBall ? far + l.halfU : far;
    return 2.0 * hit * (l.kind == kCastSun ? 1.0 : 1.0 / max(end - hit, .01 * end));
}
// A ball's light is as wide as it is at its middle; and a point's edge has a width too, or nobody would look for it.
float edgeSize(CastLamp l, float far) { return l.kind == kCastBall ? max(l.halfU, 1e-5 * far) : max(l.halfU, l.halfV); }
float edgeOf(CastLamp l, float hit, float far) { return edgeSize(l, far) * edgeEach(l, hit, far); }

#ifdef MANY
// Edges' widths are put together by the mean of this: a lamp on a post is partly hidden by it for all the ground, an edge metres
// wide, and where a narrow one crosses that the filter must not reach over it.
static const float kNarrow = 4.0;
float narrowness(float width) { return pow(width, -kNarrow); }
float3 narrowness(float3 width) { return pow(width, -kNarrow); }
float widthBy(float narrow, float met) { return pow(narrow / met, -1.0 / kNarrow); }
float3 widthBy(float3 narrow, float3 met) { return pow(narrow / met, -1.0 / kNarrow); }
#endif

// What a surface's rays to a lamp have found.
struct Asked {
    float arrived, sent;  // light, of what could arrive
    float first;          // what the first ray let by, and whether another did otherwise
    bool mixed;
    float width, met;     // the widths of the edges of what stood in the way, added up, and of how many rays
#ifdef MANY
    // there narrowness(width) of each is added up
    float shone, shines;  // of `arrived` and `sent` what the surface mirrors, and of its edges the widths' (as `width`)
    float keen;
#endif
    bool glass;           // of a kernel that cannot ask what is translucent (no GLASS): some ray met it, and should have
};
uint momentOf(CastPoint a) { return min(uint(a.moment * float(kMoments)), kMoments - 1u); }
CastLamp lampAt(ShadowFrame* f, uint lamp, CastPoint a) { return castLamp(f, momentOf(a), lamp); }
// Of a copy that is a thin sheet: its row in a structure, that of what is opaque (`which` 0) or that of what is not, as standsAt has
// it. Kept for the rays of one place, since most ask from where it stands still.
static uint2 sRows = 0u;
static uint sRowsFound = 0u;
static float3 sRowsAt = 0.0;
uint rowOf(CastScene cast, uint which, Spot s, uint mask) {
    if (s.own != kOfCopies) return 0u;
    if (any(sRowsAt != s.at)) sRowsAt = s.at, sRowsFound = 0u;
    if ((sRowsFound >> which & 1u) == 0u) sRows[which] = standsAt(cast, s.at, s.flat, s.past, s.off, mask), sRowsFound |= 1u << which;
    return sRows[which];
}
// Which of the two scenes a ray asks. `near`: its width counts, and not only the light.
enum Asks { Both, Opaque, Glass };
// `open`: false where what is opaque is known to end the way.
// `Look`: in a kernel without GLASS, whether to tell of what is translucent on the way (Asked::glass).
void ask<let what : Asks = Asks::Both, let near : bool = true, let Look : bool = false>(CastScene scene, CastScene glass, ShadowFrame* f, uint lamp, Spot shown, CastPoint a, inout Asked o, bool open = true) {
    const CastLamp l = lampAt(f, lamp, a);
#ifdef MOVES
    const uint mask = 1u << momentOf(a);
#else
    const uint mask = f->mask;
#endif
    const Spot s = spotThen(f, shown, momentOf(a));
    const float3 at = s.start(a.pixel);
    float far, weight;
    const float side = sideTo(l, s);
    const float3 way = towards(l, at, a.lamp, s.normal * side, far, weight);
    if (weight <= 0.0) return;
#ifdef MANY
    // By what this point brings to the eye, matte and mirrored together: the near end of a long lamp more than the far one, and
    // of a wide one the part that shines in the surface. The lobe is no narrower than four of the points about it.
    Skin skin = sSkin;
    skin.normal *= side;
    const float2 parts = weight * sends(skin, way, .5 * max(l.halfU, l.halfV) * (l.kind == kCastSun ? 1.0 : 1.0 / max(far, 1e-12)));
    weight = parts.x + parts.y;
    const bool solid = sSolid, sheer = sGlass;
#else
    const bool solid = f->solid != 0u, sheer = true;
#endif
    const float3 from = s.leaves(at, side);
    const float3 dir = above(way, s.flat * side);
    float begins = 0.0;
    if (kSheets && side < 0.0 && s.own != 0u) {
        const float upTo = min(ownNear(at - s.at, s.off), far);
        if (what != Asks::Glass && solid) begins = pastOwn(scene, s.own, rowOf(scene, 0u, s, mask), from, dir, upTo, mask);
#ifdef GLASS
        if (what != Asks::Opaque && sheer) begins = max(begins, pastOwn(glass, s.own, rowOf(glass, 1u, s, mask), from, dir, upTo, mask));
#endif
    }
    float hit = 0.0, v = 1.0;
    if (!open) v = 0.0;
    else if (what != Asks::Glass && solid && stopped<near>(scene, f, l.inside, from, dir, far - s.off, mask, hit, begins)) v = 0.0;
    else if (what != Asks::Opaque && sheer) {
        // Of the 64 points of a lamp neighbours are an eighth of its width apart.
        const float2 wide = float2(sqrt(min(dot(s.across, s.across), dot(s.down, s.down))), max(l.halfU, l.halfV) * .25 * (l.kind == kCastSun ? 1.0 : 1.0 / max(far, 1e-12)));
        v = letBy(glass, f, l.inside, from, dir, max(far - s.off, 0.0), mask, wide, hit, begins);
    }
#ifndef GLASS
    if (Look && v > 0.0 && f->sheer != 0u && nearGlass(f, from, dir, far - s.off)) o.glass = o.glass || meetsGlass(glass, from, dir, max(far - s.off, 0.0), mask, begins);
#endif
    if (o.sent == 0.0) o.first = v;
    else if (abs(v - o.first) > 1e-3) o.mixed = true;
    o.arrived += weight * v;
    o.sent += weight;
#ifdef MANY
    o.shone += parts.y * v, o.shines += parts.y;
#endif
    if (hit > 0.0) {
#ifdef MANY
        // In what it mirrors a surface sees no more of the lamp at once than its lobe is wide.
        const float size = edgeSize(l, far), each = edgeEach(l, hit, far);
        const float seen = min(size, 2.0 * sSkin.width * (l.kind == kCastSun ? 1.0 : l.kind == kCastBall ? far + l.halfU : far));
        o.keen += narrowness(each * seen);
        o.width += narrowness(each * lerp(size, seen, parts.y / max(weight, 1e-30)));
#else
        o.width += edgeOf(l, hit, far);
#endif
        o.met += 1.0;
    }
}
// Point k of the pattern, as this surface asks it.
CastPoint pointAt(ShadowFrame* f, uint table, uint k, Spot s) {
    CastPoint a = f->point[table][k];
#ifdef MOVES
    if (s.only < kMoments) a.moment = (float(s.only) + .5) / float(kMoments);
#endif
    return a;
}
// Point k of the pattern, or the next of its run that the surface can see: a lamp half under a surface's horizon leaves
// some pixels no point of their own, and "nothing asked" must not count as light.
CastPoint pointFor(ShadowFrame* f, uint lamp, Spot s, uint k) {
    const uint table = pointsFor(castLamp(f, 0u, lamp));
    CastPoint a = pointAt(f, table, k, s);
    for (uint q = 1; q < 16; ++q) {
        float far, weight;
        const Spot then = spotThen(f, s, momentOf(a));
        const CastLamp l = lampAt(f, lamp, a);
        towards(l, then.at, a.lamp, then.normal * sideTo(l, then), far, weight);
        if (weight > 0.0) return a;
        a = pointAt(f, table, (k & ~63u) | (k + q * 37u & 63u), s);
    }
    return a;
}
// Which of the lamps are for the thing that a triangle is of. A surface that a lamp is not for is still asked about by one ray:
// another may lie in its plane beside it, which filters over both and has to find there what is true.
uint lightsOf(ShadowFrame* f, uint triangle) { return f->reach == 0u ? 7u : drawIn((uint*)(uint64_t(f) + uint64_t(f->reach)), triangle); }
// Whether any of the lamp can light the surface at any time that the view shows.
bool everFaces(ShadowFrame* f, uint lamp, Spot s) {
#ifdef MOVES
    if (s.only < kMoments) return faces(castLamp(f, s.only, lamp), s);
    const bool still = f->turning == 0u && s.mover == 0u;
#else
    const bool still = f->turning == 0u;
#endif
    if (still) return faces(castLamp(f, 0u, lamp), s);
    for (uint m = 0; m < kMoments; ++m)
        if (faces(castLamp(f, m, lamp), spotThen(f, s, m))) return true;
    return false;
}
