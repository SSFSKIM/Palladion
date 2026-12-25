// Where a point of a surface that changes its shape is when the shutter opens and when it closes: what shape.slang's raster has at
// a pixel, for one triangle and without a raster, where the triangle's number is known already.
#pragma once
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
    float ahead;   // not 0: `from` and `to` are half the shutter apart, and the ends so much of their way before `now` and after it
    uint pad;
};
struct Way {
    float4 now;       // the clip place at the view's moment
    float4 from, to;  // (x px, y px, 1, depth) times w at the two ends: neither divided nor clamped, and w may be 0 or less
};
float3 cornerIn(float* points, uint i) { return float3(points[6u * i], points[6u * i + 1u], points[6u * i + 2u]); }
// shape.slang's `there`: a corner that the surface doesn't have at that end stays where the view has it.
float3 cornerAt(float3 now, float3 from, float3 to, float ahead, bool last) {
    float3 p = last ? to : from;
    if (ahead != 0.0) p = now + (last ? ahead : -ahead) * (to - from);
    return abs(p.x) + abs(p.y) + abs(p.z) < 1e30 ? p : now;
}
float4 atEnd(float4 rows[4], float3 p) {
    const float4 q = float4(p, 1.0);
    return float4(dot(rows[0], q), dot(rows[1], q), dot(rows[2], q), dot(rows[3], q));
}
float crossed(float2 a, float2 b) { return a.x * b.y - a.y * b.x; }

// Where the point of a triangle is that lies at `place`, in pixels of a picture of `size`: the texture's that ends->clip leads
// into, margin and all. `triangle` counts from the draw's first: for one that a view numbers `id`, whose chunk (shade.slang) is
// `c`, it is c.indices / 3 + (id - 1 & (1 << bits) - 1). Where the place lies outside the triangle, as the centre of a pixel does
// of which it covers other samples, the point is its plane's, as the raster has it.
//
// The corners' shares are those of Corners::shares (corners.slang), homogeneous, so a corner may be behind the camera. But they
// are taken from where the corners lie as seen from the place: in a triangle of a pixel's size they would otherwise be small
// differences of large products, and the point would be up to half a pixel off at 4K.
Way wayOf(ChangingShape shape, uint triangle, float2 place, float2 size) {
    const float2 to = place / size * float2(2.0, -2.0) + float2(-1.0, 1.0);
    float3 first[3], last[3];
    float4 clip[3];
    float2 off[3];
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const uint i = shape.indices[3u * triangle + k];
        const float3 p = cornerIn(shape.now, i), a = cornerIn(shape.from, i), b = cornerIn(shape.to, i);
        first[k] = cornerAt(p, a, b, shape.ahead, false), last[k] = cornerAt(p, a, b, shape.ahead, true);
        clip[k] = shape.ends->clip[0] * p.x + shape.ends->clip[1] * p.y + shape.ends->clip[2] * p.z + shape.ends->clip[3];
        off[k] = clip[k].xy - to * clip[k].w;
    }
    float3 w = float3(crossed(off[1], off[2]), crossed(off[2], off[0]), crossed(off[0], off[1]));
    w /= w.x + w.y + w.z;
    Way o;
    o.now = clip[0] * w.x + clip[1] * w.y + clip[2] * w.z;
    o.from = atEnd(shape.ends->from, first[0] * w.x + first[1] * w.y + first[2] * w.z);
    o.to = atEnd(shape.ends->to, last[0] * w.x + last[1] * w.y + last[2] * w.z);
    return o;
}
