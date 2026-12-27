// A triangle's corners, and how a place in the picture falls between them. The includer has places.slang.
#pragma once
#include "shares.slang"
PER_PIXEL float3 words3(uint* from) { return float3(asfloat(from[0]), asfloat(from[1]), asfloat(from[2])); }

struct Corners {
    uint* vertices;  // the draw's, six words each: a position and a normal
    uint3 at;        // which of them
    float3 pa, pb, pc;
    float3 ca, cb, cc;  // in clip space: x, y and w
    bool front;         // it winds as front faces do
    PER_PIXEL float3 products(float2 place, float2 size) { return cornerProducts(ca, cb, cc, clipPlace(place, size)); }
    // The corners' shares of the point of the triangle's plane at a place, in pixels of a picture of `size`.
    PER_PIXEL float3 shares(float2 place, float2 size) {
        const float3 n = products(place, size);
        return n / (n.x + n.y + n.z);
    }
    PER_PIXEL float3 point(float3 w) { return pa * w.x + pb * w.y + pc * w.z; }
    PER_PIXEL float3 normal(float3 w) {
        return words3(vertices + 6u * at.x + 3) * w.x + words3(vertices + 6u * at.y + 3) * w.y + words3(vertices + 6u * at.z + 3) * w.z;
    }
};
PER_PIXEL Corners cornersAt(uint* vertices, uint3 at, Placed place, StepUniforms* step) {
    Corners t;
    t.vertices = vertices, t.at = at;
    t.pa = words3(vertices + 6u * at.x), t.pb = words3(vertices + 6u * at.y), t.pc = words3(vertices + 6u * at.z);
    t.ca = clipAt(step, place.point(t.pa)).xyw, t.cb = clipAt(step, place.point(t.pb)).xyw, t.cc = clipAt(step, place.point(t.pc)).xyw;
    t.front = windsAsFront(t.ca, t.cb, t.cc);
    return t;
}
