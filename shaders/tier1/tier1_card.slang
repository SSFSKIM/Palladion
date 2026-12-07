// In-world 2D content of Tier 1 (FD10; snapshot.fbs InWorldCard): each Draw2D of a card is a quad on
// the card's plane whose coverage Slug computes from the path's curves, riding the transparency pass
// with alpha = paint alpha x coverage and sub-element = its position in the card's draws. Included by
// tier1_card_build (abuf_px_cs) and tier1_tile (tile), so both variants shade a card fragment alike.
//
// Coverage is the Slug algorithm (Lengyel, JCGT 6(2), 2017), ported from the reference pixel shader:
//   Reference pixel shader for the Slug algorithm. This code is made available under the MIT
//   License. Copyright 2017, by Eric Lengyel. (https://github.com/EricLengyel/Slug, MIT OR
//   Apache-2.0; NOTICE: "Slug shader code Copyright 2017 by Eric Lengyel." The patent on the
//   algorithm is dedicated to the public domain.)
// Changes from the reference: curves and bands come from linear storage buffers (one float4 pair a
// curve, band headers and lists as words) instead of textures; the footprint of a pixel in path
// units is an argument, taken by the fragment function in its own body (see tier1_tile.slang);
// both fill rules; no SLUG_WEIGHT; a pixel's coverage averaged over sub-pixels for small glyphs
// (slugPixelCoverage). The CPU builds the data (cpp/render/tier1/src/slug.cpp).
#pragma once
#include "tier1_geometry.slang"

// One Draw2D of a card at the frame (tier1 internal.h CardGlyph).
struct CardGlyph {
    float4 xf;     // a, b, c, d of the path-local -> card-plane affine map (x' = a x + c y + e, y' = b x + d y + f)
    float4 xfe;    // e, f; zw unused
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

uint slugRootCode(float y1, float y2, float y3) {
    uint i1 = asuint(y1) >> 31U;
    uint i2 = asuint(y2) >> 30U;
    uint i3 = asuint(y3) >> 29U;
    uint shift = (i2 & 2U) | (i1 & ~2U);
    shift = (i3 & 4U) | (shift & ~4U);
    return ((0x2E74U >> shift) & 0x0101U);
}

float2 slugSolveHoriz(float4 p12, float2 p3) {
    float2 a = p12.xy - p12.zw * 2.0 + p3;
    float2 b = p12.xy - p12.zw;
    float ra = 1.0 / a.y;
    float rb = 0.5 / b.y;
    float d = sqrt(max(b.y * b.y - a.y * p12.y, 0.0));
    float t1 = (b.y - d) * ra;
    float t2 = (b.y + d) * ra;
    if (abs(a.y) < 1.0 / 65536.0) { t1 = p12.y * rb; t2 = t1; }
    return float2((a.x * t1 - b.x * 2.0) * t1 + p12.x, (a.x * t2 - b.x * 2.0) * t2 + p12.x);
}

float2 slugSolveVert(float4 p12, float2 p3) {
    float2 a = p12.xy - p12.zw * 2.0 + p3;
    float2 b = p12.xy - p12.zw;
    float ra = 1.0 / a.x;
    float rb = 0.5 / b.x;
    float d = sqrt(max(b.x * b.x - a.x * p12.x, 0.0));
    float t1 = (b.x - d) * ra;
    float t2 = (b.x + d) * ra;
    if (abs(a.x) < 1.0 / 65536.0) { t1 = p12.x * rb; t2 = t1; }
    return float2((a.y * t1 - b.y * 2.0) * t1 + p12.y, (a.y * t2 - b.y * 2.0) * t2 + p12.y);
}

// Coverage of glyph g at path-local point rc, a pixel spanning unitsPerPixel path units.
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
    float4 clip : CLIPPOS;  // the depth plane's source (msaa.slang)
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
    o.clip = o.pos;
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
float slugPixelCoverage(CardGlyph g, float2 local, float4 d) {
    float2 upp = abs(d.xy) + abs(d.zw);
    float2 extent = (g.box.zw - g.box.xy) / max(upp, float2(1e-30, 1e-30)) - 3.0;  // the unpadded box, in pixels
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
// GPU's derivatives are wrong inside a non-inlined callee of a per-sample fragment function).
float4 cardColour(uint gi, float2 local, float4 d, float3 world, bool front) {
    CardGlyph g = gCard.glyphs[gi];
    float a = g.color.a * slugPixelCoverage(g, local, d);
    DrawRec d = gScene.draws[g.meta.x];
    if ((d.meta.x & kFlagDisplay) != 0) return float4(g.color.rgb * a, a);
    d.base = float4(g.color.rgb, 1.0);
    return float4(sceneRadiance(d, world, d.normal[2].xyz, front) * a, a);
}
