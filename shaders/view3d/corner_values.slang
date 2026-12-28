// What a surface's corners hold beside a position and a normal (package.fbs, Mesh), and how it changes over a pixel: for its
// images (images.slang) and for a package's shaders (found_point.slang).
#pragma once
#include "corners.slang"
struct ImageHead {
    uint uv[2];          // the corners' u and v, in words from `skin`: two sets. Of a surface given as a formula: how many corners it has
                         // from one side of its folds to the next, and the ways across which it is folded (layout.h); or, cut by
                         // the picture, where the shares of its corners begin, from the draw's vertices, and kInPatches
    uint tangent;        // likewise four a corner
    uint color;          // and linear r, g, b and opacity at each corner, or 0
    uint across, down;   // of a surface given as a formula, the samples of its grid instead, or a patch's; 0 for a mesh
    uint* skin;          // what lies on a mesh, whose points may be the frame's own
    uint value;          // in words from the draw's vertices: a number at each corner that the surface's colour follows; or 0
    uint bits;           // kHead..., from kHeadCuts on how many cutters take part of the draw away, whose CutterShapes and as many
                         // CutterPlaces come after the layers, kHeadScale, from kHeadStride on how many words the numbers are apart, and from kHeadLater on
                         // the kinds of its images after Cut (furtherKinds). Of a shader's look another thing (found_point.slang)
    uint place[2];       // of the number, as floats: times the first and the second added is its place in the colours of it. Or, with
                         // kHeadScale, first the first record of a scale's colours (images.slang, ScaleColours); without a `value`
                         // the stride is then the coordinate before the model that it takes for its number. Of a look
                         // that a shader gives: where the corners are at rest, in words from the draw's vertices, and how
                         // many words apart; or, with 0 for that, where the pattern on it lies at each, three words, from
                         // `skin`; 0 and 0: there
};
static const uint kHeadLines = 1u;  // SurfaceLines come after the images
static const uint kHeadSky = 2u;    // the image is a sky's, which is read by the direction from the middle of what shows it
static const uint kHeadScale = 32u;  // a scale gives its colour
static const uint kHeadMarks = 64u;  // a MarkList (marks.slang) comes last
static const uint kHeadCuts = 2u, kHeadStride = 8u, kHeadLater = 16u;
static const uint kHeadLayers = 1u << 31;  // SurfaceLayers (images.slang) come after the lines
// 1 << the kind of each of its images whose kind comes after Cut (ImageKind), for which a look's flags have no room.
PER_PIXEL uint furtherKinds(ImageHead h) { return (h.bits & ~kHeadLayers) >> kHeadLater << 6; }

static const uint kInPatches = 4u;
PER_PIXEL float2 cornerUv(ImageHead h, uint* vertices, uint i, uint set) {
    if (h.across != 0u && h.uv[1] == kInPatches) return float2(asfloat(vertices[h.uv[0] + 2u * i]), asfloat(vertices[h.uv[0] + 2u * i + 1u]));
    if (h.across != 0u) return float2(i % h.across, i / h.across % h.down) / float2(h.across - 1u, h.down - 1u);
    uint* at = h.skin + h.uv[set] + 2u * i;
    return float2(asfloat(at[0]), asfloat(at[1]));
}
PER_PIXEL float4 cornerColour(uint* colours, uint i) { return float4(words3(colours + 4u * i), asfloat(colours[4u * i + 3u])); }
// The way in which u grows, and the side on which v does.
PER_PIXEL float4 cornerTangent(ImageHead h, uint* vertices, uint i) {
    if (h.across != 0u) {  // from the samples on both sides, or on the corner's own side of a fold
        const bool patches = h.uv[1] == kInPatches;
        const uint down = patches ? h.across : h.down, x = i % h.across, y = i / h.across % down, of = patches ? 0u : i / h.uv[0], after = of - 1u;
        const bool foldU = of != 0u && (h.uv[1] & 1u) != 0u, foldV = of != 0u && (h.uv[1] & 2u) != 0u;
        const bool afterU = (after & 1u) != 0u, afterV = ((h.uv[1] == 3u ? after >> 1u : after) & 1u) != 0u;
        const uint a = x > 0u && !(foldU && afterU) ? i - 1u : i, b = x + 1u < h.across && !(foldU && !afterU) ? i + 1u : i;
        float3 way = words3(vertices + 6u * b) - words3(vertices + 6u * a);
        // A range given backwards turns the image and not the normal, which is by the formula's own parameters.
        const uint c = y > 0u && !(foldV && afterV) ? i - h.across : i, d = y + 1u < down && !(foldV && !afterV) ? i + h.across : i;
        float3 other = words3(vertices + 6u * d) - words3(vertices + 6u * c);
        if (patches) {  // whose points have slid, across u too: the two ways by what each of them is of u and of v
            const float2 s = cornerUv(h, vertices, b, 0u) - cornerUv(h, vertices, a, 0u), t = cornerUv(h, vertices, d, 0u) - cornerUv(h, vertices, c, 0u);
            const float turn = s.x * t.y - s.y * t.x;
            if (turn != 0.0) {
                const float3 u = (way * t.y - other * s.y) * sign(turn), v = (other * s.x - way * t.x) * sign(turn);
                way = u, other = v;
            }
        }
        const float side = dot(cross(words3(vertices + 6u * i + 3u), way), other) < 0.0 ? -1.0 : 1.0;
        return float4(way / max(length(way), 1e-30), side);
    }
    uint* at = h.skin + h.tangent + 4u * i;
    return float4(asfloat(at[0]), asfloat(at[1]), asfloat(at[2]), asfloat(at[3]));
}

// The same of a mesh that has none, whose points are the frame's own: its triangle's, by the rule that a mesh's are made by
// (python/palladion/core/meshes.py, with_tangents). It is laid across the smooth normal where it is used.
PER_PIXEL float4 triangleTangent(ImageHead h, Corners t, uint set) {
    const float2 a = cornerUv(h, t.vertices, t.at.x, set), b = cornerUv(h, t.vertices, t.at.y, set) - a, c = cornerUv(h, t.vertices, t.at.z, set) - a;
    const float side = b.x * c.y - c.x * b.y < 0.0 ? -1.0 : 1.0;
    const float3 way = ((t.pb - t.pa) * c.y - (t.pc - t.pa) * b.y) * side;
    return float4(way / max(length(way), 1e-30), side);
}
PER_PIXEL bool hasTangents(ImageHead h) { return h.across != 0u || h.tangent != 0u; }

// The corners' shares w = n / s of a place in a picture of `size`, and what they change by from this pixel to the next: n and
// s are linear in the place, by nx and ny.
PER_PIXEL float3 sharesAt(Corners t, float2 place, float2 size, out float3 wx, out float3 wy, out float3 n, out float3 nx, out float3 ny) {
    n = t.products(place, size);
    const float s = 1.0 / (n.x + n.y + n.z);
    // Of the corners as they are: these are as small as the triangle is wide, and not as its area, and lose little.
    const float3 a = t.ca, b = t.cb, c = t.cc;
    nx = float3(b.y * c.z - b.z * c.y, c.y * a.z - c.z * a.y, a.y * b.z - a.z * b.y) * (2.0 / size.x);
    ny = float3(b.z * c.x - b.x * c.z, c.z * a.x - c.x * a.z, a.z * b.x - a.x * b.z) * (-2.0 / size.y);
    const float3 w = n * s;
    wx = (nx - w * (nx.x + nx.y + nx.z)) * s, wy = (ny - w * (ny.x + ny.y + ny.z)) * s;
    return w;
}
PER_PIXEL float3 sharesAt(Corners t, float2 place, float2 size, out float3 wx, out float3 wy) {
    float3 n, nx, ny;
    return sharesAt(t, place, size, wx, wy, n, nx, ny);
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
