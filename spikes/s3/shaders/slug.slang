// Slug glyph coverage — a Slang port of the reference pixel shader of the Slug algorithm.
//
// ===================================================
// Reference pixel shader for the Slug algorithm.
// This code is made available under the MIT License.
// Copyright 2017, by Eric Lengyel.
// ===================================================
// Upstream: https://github.com/EricLengyel/Slug (dual-licensed MIT OR Apache-2.0; NOTICE: "Slug shader code
// Copyright 2017 by Eric Lengyel."). The patent on the algorithm has been dedicated to the public domain.
//
// Changes from the reference: glyph data arrives as a GlyphRec from a storage buffer instead of packed vertex
// attributes; texel loads go through Texture2D.Load; emsPerPixel is an argument, because WGSL only allows
// derivatives in uniform control flow, so the caller takes fwidth() before any branch or discard; nonzero fill
// only (no SLUG_EVENODD, no SLUG_WEIGHT).
#pragma once

#define kLogBandTextureWidth 12

struct GlyphRec {
    uint4 loc;      // band texture location x, y; band max x (vertical bands - 1), band max y (horizontal bands - 1)
    float4 band;    // band scale x, y; band offset x, y
};

uint slugCalcRootCode(float y1, float y2, float y3) {
    uint i1 = asuint(y1) >> 31U;
    uint i2 = asuint(y2) >> 30U;
    uint i3 = asuint(y3) >> 29U;
    uint shift = (i2 & 2U) | (i1 & ~2U);
    shift = (i3 & 4U) | (shift & ~4U);
    return ((0x2E74U >> shift) & 0x0101U);
}

float2 slugSolveHorizPoly(float4 p12, float2 p3) {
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

float2 slugSolveVertPoly(float4 p12, float2 p3) {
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

int2 slugCalcBandLoc(int2 glyphLoc, uint offset) {
    int2 bandLoc = int2(glyphLoc.x + int(offset), glyphLoc.y);
    bandLoc.y += bandLoc.x >> kLogBandTextureWidth;
    bandLoc.x &= (1 << kLogBandTextureWidth) - 1;
    return bandLoc;
}

float slugCalcCoverage(float xcov, float ycov, float xwgt, float ywgt) {
    float coverage = max(abs(xcov * xwgt + ycov * ywgt) / max(xwgt + ywgt, 1.0 / 65536.0), min(abs(xcov), abs(ycov)));
    return saturate(coverage);
}

// renderCoord: em-space sample position. emsPerPixel: fwidth(renderCoord), taken by the caller in uniform control flow.
float slugRender(Texture2D<float4> curveData, Texture2D<uint2> bandData, float2 renderCoord, float2 emsPerPixel, GlyphRec glyph) {
    float2 pixelsPerEm = 1.0 / emsPerPixel;
    int2 bandMax = int2(glyph.loc.zw);
    int2 bandIndex = clamp(int2(renderCoord * glyph.band.xy + glyph.band.zw), int2(0, 0), bandMax);
    int2 glyphLoc = int2(glyph.loc.xy);

    float xcov = 0.0;
    float xwgt = 0.0;
    uint2 hbandData = bandData.Load(int3(glyphLoc.x + bandIndex.y, glyphLoc.y, 0));
    int2 hbandLoc = slugCalcBandLoc(glyphLoc, hbandData.y);
    for (int curveIndex = 0; curveIndex < int(hbandData.x); curveIndex++) {
        int2 curveLoc = int2(bandData.Load(int3(hbandLoc.x + curveIndex, hbandLoc.y, 0)));
        float4 p12 = curveData.Load(int3(curveLoc, 0)) - float4(renderCoord, renderCoord);
        float2 p3 = curveData.Load(int3(curveLoc.x + 1, curveLoc.y, 0)).xy - renderCoord;
        if (max(max(p12.x, p12.z), p3.x) * pixelsPerEm.x < -0.5) break;
        uint code = slugCalcRootCode(p12.y, p12.w, p3.y);
        if (code != 0U) {
            float2 r = slugSolveHorizPoly(p12, p3) * pixelsPerEm.x;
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
    uint2 vbandData = bandData.Load(int3(glyphLoc.x + bandMax.y + 1 + bandIndex.x, glyphLoc.y, 0));
    int2 vbandLoc = slugCalcBandLoc(glyphLoc, vbandData.y);
    for (int curveIndex = 0; curveIndex < int(vbandData.x); curveIndex++) {
        int2 curveLoc = int2(bandData.Load(int3(vbandLoc.x + curveIndex, vbandLoc.y, 0)));
        float4 p12 = curveData.Load(int3(curveLoc, 0)) - float4(renderCoord, renderCoord);
        float2 p3 = curveData.Load(int3(curveLoc.x + 1, curveLoc.y, 0)).xy - renderCoord;
        if (max(max(p12.y, p12.w), p3.y) * pixelsPerEm.y < -0.5) break;
        uint code = slugCalcRootCode(p12.x, p12.z, p3.x);
        if (code != 0U) {
            float2 r = slugSolveVertPoly(p12, p3) * pixelsPerEm.y;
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
    return slugCalcCoverage(xcov, ycov, xwgt, ywgt);
}
