// How a copy goes from one end of a view's part of the shutter to the other, by its places there. The includer has places.slang's Place.
#pragma once
#include "way_ends.slang"
// The axes of the same two sides, without their lengths. A child can be flat, or reflected.
// Its stretch is not lost: we only use the basis to find the turn between the two placements.
struct Axes { float3 x, y, z; };
Axes axesOf(Place a) {
    Axes o;
    o.x = float3(a.turn[0], a.turn[1], a.turn[2]);
    o.y = float3(a.turn[3], a.turn[4], a.turn[5]);
    o.z = float3(a.turn[6], a.turn[7], a.turn[8]);
    return o;
}
float3 corner(Axes a, float3 p) { return a.x * p.x + a.y * p.y + a.z * p.z; }
float3 centre(Ends* ends, Place a) {
    precise float3 high = float3(a.high[0], a.high[1], a.high[2]) - ends->originHigh;
    precise float3 low = float3(a.low[0], a.low[1], a.low[2]) - ends->originLow;
    precise float3 middle = high + low;
    return middle;
}
float sq(float3 p) { return dot(p, p); }
bool basis(inout Axes a, float3 normal) {
    if (!(sq(normal) > 0.0)) return false;
    a.x = normalize(a.x);
    a.z = normalize(normal);
    a.y = cross(a.z, a.x);
    return true;
}
// Unit quaternion for the shorter turn, from the trace and skew part of B A^T. At half
// a revolution those both vanish, but the axis itself is fixed by the turn.
float4 turnOf(Axes a, Axes b) {
    const float4 still = float4(0, 0, 0, 1);
    if (all(a.x == b.x) && all(a.y == b.y) && all(a.z == b.z)) return still;
    float3 n = cross(a.x, a.y), m = cross(b.x, b.y);
    if (!(min(sq(n), sq(m)) > 0.0)) {
        n = cross(a.x, a.z), m = cross(b.x, b.z);
        if (!(min(sq(n), sq(m)) > 0.0)) {
            a.x = a.y, b.x = b.y;
            n = cross(a.x, a.z), m = cross(b.x, b.z);
        }
    }
    if (!basis(a, n) || !basis(b, m)) return still;
    const float3 v = cross(a.x, b.x) + cross(a.y, b.y) + cross(a.z, b.z);
    const float w = 1.0 + dot(a.x, b.x) + dot(a.y, b.y) + dot(a.z, b.z);
    if (w > 1e-6) return normalize(float4(v, w));
    float3 axis = a.x + b.x;
    if (sq(axis) < sq(a.y + b.y)) axis = a.y + b.y;
    if (sq(axis) < sq(a.z + b.z)) axis = a.z + b.z;
    return float4(normalize(axis) * (dot(axis, v) < 0.0 ? -1.0 : 1.0), 0.0);
}
float3 turn(float3 p, float3 axis, float w) {
    return p + 2.0 * cross(axis, cross(axis, p) + w * p);
}
// Only for views a half-shutter apart. Centre each span on its own view. First undo the
// relative rotation to measure growth, then rotate by half the angle either way. The
// origin moves in a straight line, as in scene::Between for an ordinary draw.
void quarter(Ends* ends, float ahead, Place a, Place b, float3 p, out float3 from, out float3 to) {
    const Axes l = axesOf(a), r = axesOf(b);
    const float4 q = turnOf(l, r);
    const float3 x = corner(l, p), y = corner(r, p);
    const bool first = ahead > 0.0;
    const float3 own = first ? x : y;
    const float3 growth = .5 * (first ? turn(y, -q.xyz, q.w) - x : y - turn(x, q.xyz, q.w));
    const float4 h = normalize(q + float4(0, 0, 0, 1));
    const float3 here = first ? centre(ends, a) : centre(ends, b), shift = .5 * (centre(ends, b) - centre(ends, a));
    from = here - shift + turn(own - growth, -h.xyz, h.w);
    to = here + shift + turn(own + growth, h.xyz, h.w);
}

