// In-world 2D content of Tier 1 (FD10; snapshot.fbs InWorldCard): each Draw2D of a card is a quad on
// the card's plane whose coverage Slug computes from the path's curves, riding the transparency pass
// with alpha = paint alpha x coverage and sub-element = its position in the card's draws. Included by
// tier1_card_build (abuf_px_cs) and tier1_tile (tile), so both variants shade a card fragment alike.
//
// Coverage is the Slug algorithm (Lengyel, JCGT 6(2), 2017), ported from the reference pixel shader:
//   Reference pixel shader for the Slug algorithm. This code is made available under the MIT
//   License. Copyright 2017, by Eric Lengyel. (https://github.com/EricLengyel/Slug, MIT OR
//   Apache-2.0; NOTICE: "Slug shader code Copyright 2017 by Eric Lengyel." The patent on the
//   algorithm is dedicated to the public domain.) The MIT License's full text, with that notice, is
//   in LICENSE-Slug.txt beside this file.
// Changes from the reference: curves and bands come from linear storage buffers (one float4 pair a
// curve, band headers and lists as words) instead of textures; the footprint of a pixel in path
// units is an argument, taken by the fragment function in its own body (see tier1_tile.slang);
// both fill rules; no SLUG_WEIGHT; a pixel's coverage averaged over sub-pixels for small glyphs
// (slugPixelCoverage); the test for a curve that is a line relative to its own size (slugLinear).
// The CPU builds the data (cpp/render/tier1/src/slug.cpp).
#pragma once
#include "tier1_geometry.slang"

// One Draw2D of a card at the frame (tier1 internal.h CardGlyph).
struct CardGlyph {
    float4 xf;     // a, b, c, d of the path-local -> card-plane affine map (x' = a x + c y + e, y' = b x + d y + f)
    float4 xfe;    // e, f; zw: the curves' bounds' width and height, path-local (unpadded)
    float4 box;    // the quad in path-local units: x0, y0, x1, y1 (the curves' bounds, padded)
    float4 band;   // band scale x, y; band offset x, y
    float4 color;  // rgb: display-linear (DisplayReferred) or the base colour (SceneReferred); a: paint alpha x opacity
    uint4 loc;     // x: the first curve; y: the first band word; z: horizontal bands; w: vertical bands
    uint4 meta;    // x: the card's draw; y: the sub-element; z: 1 even-odd, 0 non-zero
};

struct CardParams {
    StructuredBuffer<CardGlyph> glyphs;
    StructuredBuffer<float4> curves;   // two a curve: (x1, y1, x2, y2), (x3, y3, 0, 0)
    StructuredBuffer<uint> words;      // band headers (count, offset) then lists of curve indices
};
ParameterBlock<CardParams> gCard;

static const float kSlugGridArea = 64.0;  // slugPixelCoverage: n = ceil(sqrt(this / glyph pixels))

// [ForceInline] on what a tile fragment computes: Slang inlines it, so no call of it is left for the
// Metal compiler to keep, and the tile variant shades at pixel rate (tier1_tile.slang, "Inlining").
[ForceInline]
uint slugRootCode(float y1, float y2, float y3) {
    uint i1 = asuint(y1) >> 31U;
    uint i2 = asuint(y2) >> 30U;
    uint i3 = asuint(y3) >> 29U;
    uint shift = (i2 & 2U) | (i1 & ~2U);
    shift = (i3 & 4U) | (shift & ~4U);
    return ((0x2E74U >> shift) & 0x0101U);
}

// Whether a curve is a line along the solved axis: its second difference a (p1 - 2 p2 + p3) small
// against its two first differences b1 (p1 - p2) and b2 (p2 - p3), so the test is the same at any
// scale of the path's units (Slug's reference compares a with 1/65536 in em units). A line's root
// is p1 / (2 b1); where b1 is 0 the line lies along the ray (a = 0 and b2 = 0 with it: its root
// code is 0) and t = 0 stands in.
[ForceInline]
bool slugLinear(float a, float b1, float b2) { return abs(a) <= (1.0 / 65536.0) * max(abs(b1), abs(b2)); }

[ForceInline]
float2 slugSolveHoriz(float4 p12, float2 p3) {
    float2 a = p12.xy - p12.zw * 2.0 + p3;
    float2 b = p12.xy - p12.zw;
    float t1, t2;
    if (slugLinear(a.y, b.y, p12.w - p3.y)) {
        t1 = b.y != 0.0 ? p12.y * (0.5 / b.y) : 0.0;
        t2 = t1;
    } else {
        float ra = 1.0 / a.y;
        float d = sqrt(max(b.y * b.y - a.y * p12.y, 0.0));
        t1 = (b.y - d) * ra;
        t2 = (b.y + d) * ra;
    }
    return float2((a.x * t1 - b.x * 2.0) * t1 + p12.x, (a.x * t2 - b.x * 2.0) * t2 + p12.x);
}

[ForceInline]
float2 slugSolveVert(float4 p12, float2 p3) {
    float2 a = p12.xy - p12.zw * 2.0 + p3;
    float2 b = p12.xy - p12.zw;
    float t1, t2;
    if (slugLinear(a.x, b.x, p12.z - p3.x)) {
        t1 = b.x != 0.0 ? p12.x * (0.5 / b.x) : 0.0;
        t2 = t1;
    } else {
        float ra = 1.0 / a.x;
        float d = sqrt(max(b.x * b.x - a.x * p12.x, 0.0));
        t1 = (b.x - d) * ra;
        t2 = (b.x + d) * ra;
    }
    return float2((a.y * t1 - b.y * 2.0) * t1 + p12.y, (a.y * t2 - b.y * 2.0) * t2 + p12.y);
}

// Coverage of glyph g at path-local point rc, a pixel spanning unitsPerPixel path units.
[ForceInline]
float slugCoverage(CardGlyph g, float2 rc, float2 unitsPerPixel) {
    float2 pixelsPerUnit = 1.0 / unitsPerPixel;
    int2 bandMax = int2(int(g.loc.w) - 1, int(g.loc.z) - 1);
    int2 bandIndex = clamp(int2(rc * g.band.xy + g.band.zw), int2(0, 0), bandMax);
    uint words = g.loc.y;

    float xcov = 0.0;
    float xwgt = 0.0;
    uint hcount = gCard.words[words + uint(bandIndex.y) * 2u];
    uint hlist = words + gCard.words[words + uint(bandIndex.y) * 2u + 1u];
    for (uint k = 0u; k < hcount; ++k) {
        uint c = (g.loc.x + gCard.words[hlist + k]) * 2u;
        float4 p12 = gCard.curves[c] - float4(rc, rc);
        float2 p3 = gCard.curves[c + 1u].xy - rc;
        if (max(max(p12.x, p12.z), p3.x) * pixelsPerUnit.x < -0.5) break;
        uint code = slugRootCode(p12.y, p12.w, p3.y);
        if (code != 0U) {
            float2 r = slugSolveHoriz(p12, p3) * pixelsPerUnit.x;
            if ((code & 1U) != 0U) {
                xcov += saturate(r.x + 0.5);
                xwgt = max(xwgt, saturate(1.0 - abs(r.x) * 2.0));
            }
            if (code > 1U) {
                xcov -= saturate(r.y + 0.5);
                xwgt = max(xwgt, saturate(1.0 - abs(r.y) * 2.0));
            }
        }
    }

    float ycov = 0.0;
    float ywgt = 0.0;
    uint vheader = words + (g.loc.z + uint(bandIndex.x)) * 2u;
    uint vcount = gCard.words[vheader];
    uint vlist = words + gCard.words[vheader + 1u];
    for (uint k = 0u; k < vcount; ++k) {
        uint c = (g.loc.x + gCard.words[vlist + k]) * 2u;
        float4 p12 = gCard.curves[c] - float4(rc, rc);
        float2 p3 = gCard.curves[c + 1u].xy - rc;
        if (max(max(p12.y, p12.w), p3.y) * pixelsPerUnit.y < -0.5) break;
        uint code = slugRootCode(p12.x, p12.z, p3.x);
        if (code != 0U) {
            float2 r = slugSolveVert(p12, p3) * pixelsPerUnit.y;
            if ((code & 1U) != 0U) {
                ycov -= saturate(r.x + 0.5);
                ywgt = max(ywgt, saturate(1.0 - abs(r.x) * 2.0));
            }
            if (code > 1U) {
                ycov += saturate(r.y + 0.5);
                ywgt = max(ywgt, saturate(1.0 - abs(r.y) * 2.0));
            }
        }
    }

    float coverage = max(abs(xcov * xwgt + ycov * ywgt) / max(xwgt + ywgt, 1.0 / 65536.0), min(abs(xcov), abs(ycov)));
    if (g.meta.z != 0u) return 1.0 - abs(1.0 - frac(coverage * 0.5) * 2.0);
    return saturate(coverage);
}

struct CardVSOut {
    float4 pos : SV_Position;
    float3 world : WORLDPOS;
    float2 local : PATHPOS;  // path-local position: Slug's sample point, at the pixel centre
    nointerpolation uint glyph : GLYPHIDX;
};

// Six vertices a glyph (two triangles over its quad), vertex v of glyph v / 6: the vertex range of a
// card's glyphs is the range of its records, times six.
[shader("vertex")]
CardVSOut vsCard(uint vid : SV_VulkanVertexID) {
    uint gi = vid / 6u;
    uint k = vid % 6u;
    CardGlyph g = gCard.glyphs[gi];
    uint corner = (k == 0u || k == 3u) ? 0u : k == 1u ? 1u : (k == 2u || k == 4u) ? 2u : 3u;
    float2 l = float2(corner == 0u || corner == 3u ? g.box.x : g.box.z, corner < 2u ? g.box.y : g.box.w);
    float3 q = float3(g.xf.x * l.x + g.xf.z * l.y + g.xfe.x, g.xf.y * l.x + g.xf.w * l.y + g.xfe.y, 0.0);
    DrawRec d = gScene.draws[g.meta.x];
    CardVSOut o;
    o.pos = mulCols(d.mvp, q, 1.0);
    o.world = mulCols(d.model, q, 1.0).xyz;
    o.local = l;
    o.glyph = gi;
    return o;
}

// The coverage of a pixel: Slug's over an n x n grid of sub-pixels, each with its own footprint, n
// from the glyph's size on screen. One evaluation filters a pixel along two rays through its centre,
// which misses the area of an edge pixel by up to a quarter at small sizes; against the exact area
// of typeset text its mean error over the inked pixels is about 0.5 / (pixels per em), and n x n
// sub-pixels divide it by about n^2 (measured on the GPU test's text, frame_gpu_test.cpp). n holds
// the mean under FD15's 0.01 down to text of about 8 pixels a glyph, and is 1 for glyphs over about
// 64 pixels, so a glyph costs at most about what one of 64 pixels does. d: ddx(local), ddy(local).
[ForceInline]
float slugPixelCoverage(CardGlyph g, float2 local, float4 d) {
    float2 upp = abs(d.xy) + abs(d.zw);
    float2 extent = g.xfe.zw / max(upp, float2(1e-30, 1e-30));  // the curves' bounds, in pixels (not the padded quad)
    float n = clamp(ceil(sqrt(kSlugGridArea / max(max(extent.x, extent.y), 1.0))), 1.0, 4.0);
    if (n == 1.0) return slugCoverage(g, local, upp);
    float inv = 1.0 / n;
    float sum = 0.0;
    for (float sy = 0.5; sy < n; sy += 1.0)
        for (float sx = 0.5; sx < n; sx += 1.0)
            sum += slugCoverage(g, local + (sx * inv - 0.5) * d.xy + (sy * inv - 0.5) * d.zw, upp * inv);
    return sum * inv * inv;
}

// A card fragment's premultiplied colour (display-linear, or pre-exposed radiance lit as a surface
// of the paint's colour with the card's normal, roughness 1 and no metal), alpha = paint alpha x
// coverage. d: ddx(local), ddy(local), taken by the fragment function in its own body (an Apple
// GPU's derivatives are wrong inside a non-inlined callee of a per-sample fragment function). A
// glyph whose path-to-card map mirrors (negative determinant) has its quad wound the other way, so
// the rasteriser's facing is turned back to the card's before lighting.
[ForceInline]
float4 cardColour<let NL : int>(uint gi, float2 local, float4 d, float3 world, bool front) {
    CardGlyph g = gCard.glyphs[gi];
    float a = g.color.a * slugPixelCoverage(g, local, d);
    DrawRec r = gScene.draws[g.meta.x];
    if ((r.meta.x & kFlagDisplay) != 0) return float4(g.color.rgb * a, a);
    r.base = float4(g.color.rgb, 1.0);
    bool mirrored = g.xf.x * g.xf.w - g.xf.z * g.xf.y < 0.0;
    return float4(sceneRadiance<NL>(r, world, r.normal[2].xyz, front != mirrored) * a, a);
}

// The depth of card draw `draw`'s plane at the centre of pixel p, and its slopes per pixel: (z, A, B).
// Every layer of a card lies in the card's plane, so each takes its depth from the plane, never from
// its own primitive (whose interpolated depth and screen derivatives round differently from another
// layer's, so that an ulp, not the card's order, would decide which is in front). The arithmetic is
// internal.h's card_depth_plane: every product exact and every sum one rounded addition in a fixed
// order, so the bits do not depend on the stage that computes them or on how it was compiled
// (contraction included), and a sample's depth from these slopes (tier1_list.slang's sampleDepthAt)
// is exact likewise. The CPU's card_centre_depth is the same arithmetic (its tests).
[ForceInline]
float3 cardDepth(uint draw, int2 p) {
    float4 q = gScene.draws[draw].plane;
    uint xy = asuint(q.w);
    uint m = max(gScene.step.size.x, gScene.step.size.y);
    uint k = min(11u, 24u - ((asuint(float(m)) >> 23) - 126u));  // internal.h's card_piece_bits: m's bit length from its exponent (m < 2^24, exact)
    uint mask = 0xFFFFFFFFu << (24u - k);
    float dx = float(p.x - int(xy & 0xFFFFu)), dy = float(p.y - int(xy >> 16));
    float a1 = asfloat(asuint(q.y) & mask), b1 = asfloat(asuint(q.z) & mask);
    float a2 = q.y - a1, b2 = q.z - b1;
    float z = q.x + a1 * dx;
    z = z + a2 * dx;
    z = z + b1 * dy;
    z = z + b2 * dy;
    return float3(z, q.y, q.z);
}

// Whether a card fragment adds a layer: its premultiplied colour or its alpha, as the layer stores
// them (halves), is not zero. A layer whose alpha rounds to zero still adds its radiance (a faint card
// of high radiance). Both variants decide by this, at this precision; whether the layer is an entity
// (FD5) is decided by its stored alpha alone, when the list is composited (tier1_list.slang's under).
[ForceInline]
bool cardLayerKept(float4 c) { return ((f2h(c.r) | f2h(c.g) | f2h(c.b) | f2h(c.a)) & 0x7fffu) != 0u; }
