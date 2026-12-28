// A lamp as a strand has it: one way, as wide as the lamp is seen from there.
#pragma once
#include "frame.h.slang"

struct LampSeen {
    float3 way;     // unit, in the lamps' space
    float far;
    float3 x, y;    // half of its two sides, or the like, over how far off it is: how far its ways go to either side
    float round;    // the mean square of a place on it, along x or y: 1/3 of a rectangle's, 1/4 of a disc's
    float3 light;   // what a thing gets that faces it, by the mean over the lamp
};
float coneOf(StrandLamp l, float3 way) {  // lamps.slang's coneLets, at a point
    if ((l.flags & STRAND_CONE) == 0u) return 1.0;
    const float3 off = way - l.x;
    const float in = l.y.x - dot(off, off), t = saturate(in / max(l.y.y, 1e-9));
    return l.y.y > 0.0 ? t * t * (3.0 - 2.0 * t) : in >= 0.0 ? 1.0 : 0.0;
}
// The way to a lamp from where it is itself is one like any other.
float3 toLamp(float3 at, float3 from) {
    const float3 to = at - from;
    return dot(to, to) > 1e-12 ? to : float3(0.0, 0.0, 1e-6);
}
void aside(float3 n, float r, out float3 x, out float3 y) {
    const float3x3 a = axesOf(n);
    x = a[0] * r, y = a[1] * r;
}
LampSeen lampSeen(StrandLamp l, float3 at) {
    LampSeen o;
    o.x = o.y = 0.0, o.round = 0.25;
    if (l.kind == STRAND_RECTANGLE) {
        const float3 to = toLamp(l.at, at), n = cross(l.x, l.y);
        o.far = max(length(to), 1e-6), o.way = to / o.far, o.round = 1.0 / 3.0;
        o.x = (l.x - o.way * dot(l.x, o.way)) / o.far, o.y = (l.y - o.way * dot(l.y, o.way)) / o.far;
        // By three places of Gauss along each side.
        float sum = 0.0;
        [ForceUnroll] for (int k = 0; k < 9; ++k) {
            const int2 q = int2(k % 3, k / 3) - 1;
            const float3 p = to + l.x * (0.77459667 * float(q.x)) + l.y * (0.77459667 * float(q.y));
            const float r = rsqrt(max(dot(p, p), 1e-12)), c = dot(p, n);
            sum += (q.x == 0 ? 4.0 / 9.0 : 5.0 / 18.0) * (q.y == 0 ? 4.0 / 9.0 : 5.0 / 18.0) * ((l.flags & STRAND_TWO_SIDED) != 0u ? abs(c) : max(c, 0.0)) * r * r * r;
        }
        o.light = l.light * (4.0 * sum);
        return o;
    }
    if (l.kind == STRAND_BALL) {
        const float3 to = toLamp(l.at, at);
        const float r2 = dot(to, to), one2 = 1.0 / max(r2, l.size * l.size * 1.0001);
        o.far = sqrt(max(r2, 1e-12)), o.way = to / o.far;
        aside(o.way, l.size / max(o.far, l.size), o.x, o.y);
        o.light = l.light * (one2 * coneOf(l, -o.way));
        return o;
    }
    o.far = 1e6, o.way = l.at, o.light = l.light;
    if (l.kind == STRAND_SUN) aside(o.way, l.size, o.x, o.y);
    return o;
}
// The way to one place of it: `of` from -1 to 1 along each side.
float3 lampWay(StrandLamp l, LampSeen s, float2 of, out float far) {
    if (l.kind != STRAND_RECTANGLE) of *= sqrt(max(1.0 - 0.5 * of.yx * of.yx, 0.0));  // onto a disc
    const float3 d = s.way + s.x * of.x + s.y * of.y;
    const float r = length(d);
    far = s.far * r;
    return d / r;
}
