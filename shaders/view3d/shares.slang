// How a place in the picture falls between the corners of a triangle.
#pragma once
#ifndef PER_PIXEL  // [ForceInline] where a call is a cost (tile_draw.slang)
#define PER_PIXEL
#endif
// A place, in pixels of a picture of `size`, as clip space has it over w.
PER_PIXEL float2 clipPlace(float2 place, float2 size) { return place / size * float2(2.0, -2.0) + float2(-1.0, 1.0); }

// For the corners' clip x, y and w: n, so that n / (n.x + n.y + n.z) are their shares of the point of the triangle's plane at the
// place `to`. Homogeneous: no corner is divided by its own w, which may be behind the camera. The corners are taken from where
// they lie as seen from the place, before anything is multiplied: in a triangle of a pixel's size the products would otherwise
// be large and their differences small, and at 4K the point would lie up to half a pixel off.
PER_PIXEL float3 cornerProducts(float3 a, float3 b, float3 c, float2 to) {
    const float2 u = a.xy - to * a.z, v = b.xy - to * b.z, w = c.xy - to * c.z;
    return float3(v.x * w.y - v.y * w.x, w.x * u.y - w.y * u.x, u.x * v.y - u.y * v.x);
}
// Whether they wind as a front face's do: det(a, b, c) > 0, with b and c as they lie from a, for the same reason. What is
// compared is that determinant times a's w.
PER_PIXEL bool windsAsFront(float3 a, float3 b, float3 c) {
    const float2 v = b.xy * a.z - a.xy * b.z, w = c.xy * a.z - a.xy * c.z;
    return (v.x * w.y - v.y * w.x > 0.0) == (a.z > 0.0);
}
