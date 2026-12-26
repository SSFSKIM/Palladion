// What a surface's corners hold beside a position and a normal (package.fbs, Mesh), and how it changes over a pixel: for its
// images (images.slang) and for a package's shaders (found_point.slang).
#pragma once
#include "corners.slang"
struct ImageHead {
    uint uv[2];          // the corners' u and v, in words from `skin`: two sets
    uint tangent;        // likewise four a corner
    uint color;          // and linear r, g, b and opacity at each corner, or 0
    uint across, down;   // of a surface given as a formula, the samples of its grid instead; 0 for a mesh
    uint* skin;          // what lies on a mesh, whose points may be the frame's own
    uint value;          // in words from the draw's vertices: a number at each corner that the surface's colour follows; or 0
    uint bits;           // kHead..., from kHeadCuts on how many cutters take part of the draw away, whose CutterShapes and as many
                         // CutterPlaces come last, and from kHeadStride on how many words the numbers are apart. Of a shader's
                         // look another thing (found_point.slang)
    float scale, shift;  // which make its place in the colours of it
};
static const uint kHeadLines = 1u;  // SurfaceLines come after the images
static const uint kHeadSky = 2u;    // the image is a sky's, which is read by the direction from the middle of what shows it
static const uint kHeadCuts = 2u, kHeadStride = 8u;

PER_PIXEL float2 cornerUv(ImageHead h, uint i, uint set) {
    if (h.across != 0u) return float2(i % h.across, i / h.across) / float2(h.across - 1u, h.down - 1u);
    uint* at = h.skin + h.uv[set] + 2u * i;
    return float2(asfloat(at[0]), asfloat(at[1]));
}
PER_PIXEL float4 cornerColour(uint* colours, uint i) { return float4(words3(colours + 4u * i), asfloat(colours[4u * i + 3u])); }
// The way in which u grows, and the side on which v does.
PER_PIXEL float4 cornerTangent(ImageHead h, uint* vertices, uint i) {
    if (h.across != 0u) {  // from the samples on both sides
        const uint x = i % h.across;
        const uint a = x > 0u ? i - 1u : i, b = x + 1u < h.across ? i + 1u : i;
        const float3 way = words3(vertices + 6u * b) - words3(vertices + 6u * a);
        // A range given backwards turns the image and not the normal, which is by the formula's own parameters.
        const uint y = i / h.across, c = y > 0u ? i - h.across : i, d = y + 1u < h.down ? i + h.across : i;
        const float3 other = words3(vertices + 6u * d) - words3(vertices + 6u * c);
        const float side = dot(cross(words3(vertices + 6u * i + 3u), way), other) < 0.0 ? -1.0 : 1.0;
        return float4(way / max(length(way), 1e-30), side);
    }
    uint* at = h.skin + h.tangent + 4u * i;
    return float4(asfloat(at[0]), asfloat(at[1]), asfloat(at[2]), asfloat(at[3]));
}

// The same of a mesh that has none, whose points are the frame's own: its triangle's, by the rule that a mesh's are made by
// (python/palladion/core/meshes.py, with_tangents). It is laid across the smooth normal where it is used.
PER_PIXEL float4 triangleTangent(ImageHead h, Corners t, uint set) {
    const float2 a = cornerUv(h, t.at.x, set), b = cornerUv(h, t.at.y, set) - a, c = cornerUv(h, t.at.z, set) - a;
    const float side = b.x * c.y - c.x * b.y < 0.0 ? -1.0 : 1.0;
    const float3 way = ((t.pb - t.pa) * c.y - (t.pc - t.pa) * b.y) * side;
    return float4(way / max(length(way), 1e-30), side);
}
PER_PIXEL bool hasTangents(ImageHead h) { return h.across != 0u || h.tangent != 0u; }

// The corners' shares w = n / s of a place in a picture of `size`, and what they change by from this pixel to the next: n and
// s are linear in the place.
PER_PIXEL float3 sharesAt(Corners t, float2 place, float2 size, out float3 wx, out float3 wy) {
    const float3 to = float3(place / size * float2(2.0, -2.0) + float2(-1.0, 1.0), 1.0);
    const float3 n = float3(dot(t.bc, to), dot(t.ca, to), dot(t.ab, to));
    const float s = 1.0 / (n.x + n.y + n.z);
    const float3 nx = float3(t.bc.x, t.ca.x, t.ab.x) * (2.0 / size.x), ny = float3(t.bc.y, t.ca.y, t.ab.y) * (-2.0 / size.y);
    const float3 w = n * s;
    wx = (nx - w * (nx.x + nx.y + nx.z)) * s, wy = (ny - w * (ny.x + ny.y + ny.z)) * s;
    return w;
}

// Shares `w` of a place past the triangle's edge, for the nearest place in it: a pixel's centre may lie outside of what the pixel
// sees. Shares cut off at 0 are those of another place: along a long thin triangle one that is many pixels away.
PER_PIXEL float3 nearestIn(float3 w, float3 wx, float3 wy) {
    [ForceUnroll] for (uint k = 0u; k < 2u; ++k) {
        const float least = min(w.x, min(w.y, w.z));
        if (least >= 0.0) continue;
        const float2 up = least == w.x ? float2(wx.x, wy.x) : least == w.y ? float2(wx.y, wy.y) : float2(wx.z, wy.z);  // across its edge
        w -= (wx * up.x + wy * up.y) * (least / max(dot(up, up), 1e-30));
    }
    w = max(w, 0.0);
    return w / max(w.x + w.y + w.z, 1e-30);
}
