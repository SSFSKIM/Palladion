// What a surface's corners hold beside a position and a normal (package.fbs, Mesh), and how it changes over a pixel: for its
// images (images.slang) and for a package's shaders (found_point.slang).
#pragma once
#include "corners.slang"
struct ImageHead {
    uint uv[2];          // the corners' u and v, in words from the draw's vertices: two sets
    uint tangent;        // likewise four a corner
    uint across, down;   // of a surface given as a formula, the samples of its grid instead; 0 for a mesh
    uint after;          // what comes after them: 1 for SurfaceLines (then SurfaceLayers, which `kindsAfter` says), and twice as many as there
                         // are cutters that take part of the draw away, for CutterShapes and as many CutterPlaces; its high half:
                         // kindsAfter. Of a shader's look otherwise (found_point.slang)
    uint color;          // as uv: linear r, g, b and opacity at each corner, or 0
    uint value, stride;  // as uv: a number at each corner, this many words apart, that the surface's colour follows; or 0
    float scale, shift;  // which make its place in the colours of it
    uint list;           // the first record of a scale's colours (images.slang, ScaleColours), or 0; without `value`, `stride` is
                         // then the coordinate before the model that it takes for its number
};
// What the high half of ImageHead.after holds: 1 where its image is a sky's, which is read by the direction from the middle of
// what shows it; and 1 << the kind of each of its images whose kind comes after Cut, for which a look's flags have no room; and
// kLayersToo (images.slang).
PER_PIXEL uint kindsAfter(ImageHead h) { return h.after >> 16; }
PER_PIXEL uint cuttersOf(ImageHead h) { return (h.after & 0xFFFFu) >> 1; }

PER_PIXEL float2 cornerUv(ImageHead h, uint* vertices, uint i, uint set) {
    if (h.across != 0u) return float2(i % h.across, i / h.across) / float2(h.across - 1u, h.down - 1u);
    uint* at = vertices + h.uv[set] + 2u * i;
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
    uint* at = vertices + h.tangent + 4u * i;
    return float4(asfloat(at[0]), asfloat(at[1]), asfloat(at[2]), asfloat(at[3]));
}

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
// The shares at the place of the triangle that is nearest in the picture to a place `w` just outside of it, where the middle of a
// pixel may lie that sees it. Setting to nothing the shares below nothing would slide it along a long thin triangle, by as much of
// the triangle's length as it lies outside by of its width.
PER_PIXEL float3 nearestIn(float3 w, float3 wx, float3 wy) {
    [ForceUnroll] for (uint i = 0u; i < 3u; ++i) {
        const float2 up = float2(wx[i], wy[i]);  // the way in which this share grows
        w += (up.x * wx + up.y * wy) * (max(-w[i], 0.0) / max(dot(up, up), 1e-30));
    }
    w = max(w, 0.0);  // past a corner
    return w / max(w.x + w.y + w.z, 1e-30);
}
