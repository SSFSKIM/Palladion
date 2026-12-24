// A triangle's corners, and how a place in the picture falls between them. The includer has tier1_scene.slang's records.
#pragma once
#ifndef PER_PIXEL  // [ForceInline] where a call is a cost (tile_draw.slang)
#define PER_PIXEL
#endif
PER_PIXEL float3 words3(uint* from) { return float3(asfloat(from[0]), asfloat(from[1]), asfloat(from[2])); }
PER_PIXEL float3 clipOf(DrawRec d, float3 p) { return (d.mvp[0] * p.x + d.mvp[1] * p.y + d.mvp[2] * p.z + d.mvp[3]).xyw; }

struct Corners {
    uint* vertices;  // the draw's, six words each: a position and a normal
    uint3 at;        // which of them
    float3 pa, pb, pc;
    float3 bc, ca, ab;  // of the corners' clip positions, crossed
    bool front;         // it winds as front faces do
    // The corners' shares of the point of the triangle's plane at a place, in pixels of a picture of `size`: homogeneous,
    // so that no corner is divided by its own w, which may be behind the camera.
    PER_PIXEL float3 shares(float2 place, float2 size) {
        const float3 to = float3(place / size * float2(2.0, -2.0) + float2(-1.0, 1.0), 1.0);
        const float3 w = float3(dot(bc, to), dot(ca, to), dot(ab, to));
        return w / (w.x + w.y + w.z);
    }
    PER_PIXEL float3 point(float3 w) { return pa * w.x + pb * w.y + pc * w.z; }
    PER_PIXEL float3 normal(float3 w) {
        return words3(vertices + 6u * at.x + 3) * w.x + words3(vertices + 6u * at.y + 3) * w.y + words3(vertices + 6u * at.z + 3) * w.z;
    }
};
PER_PIXEL Corners cornersAt(uint* vertices, uint3 at, DrawRec d) {
    Corners t;
    t.vertices = vertices, t.at = at;
    t.pa = words3(vertices + 6u * at.x), t.pb = words3(vertices + 6u * at.y), t.pc = words3(vertices + 6u * at.z);
    const float3 a = clipOf(d, t.pa), b = clipOf(d, t.pb), c = clipOf(d, t.pc);
    t.bc = cross(b, c), t.ca = cross(c, a), t.ab = cross(a, b);
    t.front = dot(a, t.bc) > 0.0;
    return t;
}
