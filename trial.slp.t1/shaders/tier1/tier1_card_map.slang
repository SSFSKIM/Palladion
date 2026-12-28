// A glyph's pixel map (K6.h; internal.h, card_glyph_map): the CPU composes, per step and glyph in
// double, the map from a pixel's offset to the card's anchor to the glyph's homogeneous path point, as
// three rows x, y, w in the card depth plane's layout; the fragment takes the pixel's path point as
// hi + lo and its derivatives per pixel. Every operation is fixed (precise or an explicit fma), so the
// bits do not depend on contraction; internal.h's card_glyph_point is the CPU's mirror, and CardMapGpu
// (cpp/render/tier1/tests/card_depth_gpu_test.cpp) holds the device to it. No globals: included by
// tier1_card and by the check module.
#pragma once
#include "tier1_depth.slang"

// One row of a glyph's pixel map at the pixel offset o from the card's anchor (internal.h,
// card_glyph_map): a dX + b dY + c as hi + lo, a and b as four k-bit pieces, c as hi + lo, summed
// as cardPlaneDepth sums (exact products, each added by TwoSum), so no contraction changes a bit.
[ForceInline]
float2 cardRow(float4 a, float4 b, float2 c, float2 o) {
    float s = c.x, e = c.y;
    precise float t0 = a.x * o.x; cardTwoSum(s, e, t0);
    precise float u0 = b.x * o.y; cardTwoSum(s, e, u0);
    precise float t1 = a.y * o.x; cardTwoSum(s, e, t1);
    precise float u1 = b.y * o.y; cardTwoSum(s, e, u1);
    precise float t2 = a.z * o.x; cardTwoSum(s, e, t2);
    precise float u2 = b.z * o.y; cardTwoSum(s, e, u2);
    precise float t3 = a.w * o.x; cardTwoSum(s, e, t3);
    precise float u3 = b.w * o.y; cardTwoSum(s, e, u3);
    // Renormalised by Fast2Sum, so that cardDiv and the derivatives take lo as below hi's last bit: near
    // the horizon w's gathered error reached 7e-4 of s. Fast2Sum is exact when |s| >= |e|. Where a row
    // cancels below its gathered error (|s| < |e|, only within about 2^-24 of the row's terms of its zero
    // line) the pair may miss s + e by up to an ulp of the sum, about 2^-47 of the terms: the path point
    // there is near the glyph's origin and moves by that in path units, far below a pixel, and the CPU's
    // mirror computes the same bits, so neither CardMapGpu's gap nor the point's accuracy changes.
    precise float n = s + e;
    precise float l = e - (n - s);
    return float2(n, l);
}

// x / w for two hi + lo values: the quotient's hi and lo. The remainder x.hi - q w.hi is exact in one
// fma (its only use: a fused fma, as Metal's fma is by definition and the device test holds Vulkan's).
[ForceInline]
float2 cardDiv(float2 x, float2 w) {
    float q1 = x.x / w.x;
    precise float r1 = fma(-q1, w.x, x.x);
    precise float r2 = r1 + x.y;
    precise float r3 = fma(-q1, w.y, r2);
    float q2 = r3 / w.x;
    precise float n = q1 + q2;
    precise float l = q2 - (n - q1);
    return float2(n, l);
}

// The numerator of one derivative of the path point P = x / w along a pixel axis: a - P aw, for the
// axis's coefficients of x (a) and of w (aw), each four k-bit pieces. The leading pieces' difference is
// one fma, rounded once as a difference, and the smaller pieces' (2^-11 of a and below) are added after
// it, so the result's accuracy does not rest on a and P aw not cancelling; every operation is fixed
// (precise or an explicit fma), so no contraction changes a bit.
[ForceInline]
float cardSlope(float4 a, float2 P, float4 aw) {
    precise float f0 = fma(-P.x, aw.x, a.x);
    precise float f1 = fma(-P.x, aw.y, a.y);
    precise float a2 = a.z + a.w;
    precise float w2 = aw.z + aw.w;
    precise float f2 = fma(-P.x, w2, a2);
    precise float w01 = aw.x + aw.y;
    precise float lw = P.y * w01;
    precise float r = (f1 + f2) - lw;
    precise float n = f0 + r;
    return n;
}

// A glyph's pixel map as the vertex passes it: rows x and y, a then b (four pieces each), w's, and the
// three rows' c (hi, lo), with the card's anchor.
struct CardMap {
    float4 xa, xb, ya, yb, wa, wb;
    float4 cxy;  // x's c, y's c
    float2 cw;   // w's c
};

// The path point of the glyph at the centre of pixel p (hi in at, lo in atLo) and its derivatives per
// pixel in x and y; false where the map puts the pixel behind the camera or the card is edge-on.
[ForceInline]
bool cardFootprint(CardMap m, uint anchor, int2 p, out float2 at, out float2 atLo, out float4 d) {
    at = float2(0.0, 0.0);
    atLo = float2(0.0, 0.0);
    d = float4(0.0, 0.0, 0.0, 0.0);
    float2 o = float2(float(p.x - int(anchor & 0xFFFFu)), float(p.y - int(anchor >> 16)));
    float2 w = cardRow(m.wa, m.wb, m.cw, o);
    if (!(w.x > 0.0)) return false;
    float2 x = cardDiv(cardRow(m.xa, m.xb, m.cxy.xy, o), w);
    float2 y = cardDiv(cardRow(m.ya, m.yb, m.cxy.zw, o), w);
    at = float2(x.x, y.x);
    atLo = float2(x.y, y.y);
    float iw = 1.0 / w.x;
    d = float4(cardSlope(m.xa, x, m.wa) * iw, cardSlope(m.ya, y, m.wa) * iw, cardSlope(m.xb, x, m.wb) * iw,
               cardSlope(m.yb, y, m.wb) * iw);
    return true;
}
