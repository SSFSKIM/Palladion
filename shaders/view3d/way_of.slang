// Where a point of a surface that changes its shape is when the shutter opens and when it closes: what shape.slang's raster has at
// a pixel, for one triangle and without a raster, where the triangle's number is known already.
#pragma once
#include "shares.slang"
// What cpp's view3d::DrawEnds begins with (shape.slang's Ends).
struct ShapeEnds {
    float4 clip[4];         // the draw's matrix to clip, column after column
    float4 from[4], to[4];  // object space to (x px, y px, 1, depth) times w, row after row
};
// A draw that changes its shape: cpp's shutter_step::ChangingShape. Copies, whose corners go through their places, are none.
struct ChangingShape {
    ShapeEnds* ends;
    float* now;    // six floats a corner: the view's step, and the two ends
    float* from;
    float* to;
    uint* indices;
    // Not 0: `from` and `to` are half the shutter apart, and the ends so much of their way before `now` and after it. Below 0: `now`
    // is between the two, and a corner is at the ends where the parabola through all three leads.
    float ahead;
    uint first;    // the number of its first triangle in the frame, less one
};
struct Way {
    float4 now;       // the clip place at the view's moment
    float4 from, to;  // (x px, y px, 1, depth) times w at the two ends: neither divided nor clamped, and w may be 0 or less
};
float3 cornerIn(float* points, uint i) { return float3(points[6u * i], points[6u * i + 1u], points[6u * i + 2u]); }
// shape.slang's `there`: a corner that the surface doesn't have at that end stays where the view has it.
float3 cornerAt(float3 now, float3 from, float3 to, float ahead, bool last) {
    float3 p = last ? to : from;
    if (ahead > 0.0) p = now + (last ? ahead : -ahead) * (to - from);
    if (ahead < 0.0) p = 3.0 * (p - now) + (last ? from : to);
    return abs(p.x) + abs(p.y) + abs(p.z) < 1e30 ? p : now;
}
float4 atEnd(float4 rows[4], float3 p) {
    const float4 q = float4(p, 1.0);
    return float4(dot(rows[0], q), dot(rows[1], q), dot(rows[2], q), dot(rows[3], q));
}
// Of the point at `place` in a triangle whose corners are at `now`, `first` and `last`.
Way wayBetween(ShapeEnds* ends, float3 now[3], float3 first[3], float3 last[3], float2 place, float2 size, bool within) {
    float4 clip[3];
    [ForceUnroll] for (uint k = 0; k < 3; ++k) clip[k] = ends->clip[0] * now[k].x + ends->clip[1] * now[k].y + ends->clip[2] * now[k].z + ends->clip[3];
    float3 w = cornerProducts(clip[0].xyw, clip[1].xyw, clip[2].xyw, clipPlace(place, size));
    if (within) {  // beside a corner that is behind the camera too: what is seen there is in front of it
        w = max(dot(w, float3(clip[0].w, clip[1].w, clip[2].w)) < 0.0 ? -w : w, 0.0);
        if (all(w == 0.0)) w = float3(1.0);
    }
    w /= w.x + w.y + w.z;
    Way o;
    o.now = clip[0] * w.x + clip[1] * w.y + clip[2] * w.z;
    o.from = atEnd(ends->from, first[0] * w.x + first[1] * w.y + first[2] * w.z);
    o.to = atEnd(ends->to, last[0] * w.x + last[1] * w.y + last[2] * w.z);
    return o;
}

// Where the point of a triangle is that lies at `place`, in pixels of a picture of `size`: the texture's that ends->clip leads
// into, margin and all. `triangle` counts from the draw's first: for one that a view numbers `id`, whose chunk (shade.slang) is
// `c`, it is c.indices / 3 + (id - 1 & (1 << bits) - 1). Where the place lies outside the triangle, as the centre of a pixel does
// of which it covers other samples, the point is its plane's, as the raster has it; or with `within` one that the triangle has.
Way wayOf(ChangingShape shape, uint triangle, float2 place, float2 size, bool within = false) {
    float3 now[3], first[3], last[3];
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const uint i = shape.indices[3u * triangle + k];
        const float3 p = cornerIn(shape.now, i), a = cornerIn(shape.from, i), b = cornerIn(shape.to, i);
        now[k] = p, first[k] = cornerAt(p, a, b, shape.ahead, false), last[k] = cornerAt(p, a, b, shape.ahead, true);
    }
    return wayBetween(shape.ends, now, first, last, place, size, within);
}
