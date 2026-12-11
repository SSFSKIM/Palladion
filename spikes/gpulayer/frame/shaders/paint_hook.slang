// The resolve's package-paint hook (spike B, design 4.12): a command whose paint kind is kPaintKindPackage takes its
// colour per pixel, the draw's own colour modulating the paint's. Form 1 reads the package kernel's product (an
// intermediate); form 2 is the resolve specialised over the author's type (PglPaint, which a builder would name),
// evaluating it only where a command covers the pixel. Both round the paint's colour to binary16 the same way, so
// the forms differ only where the device evaluates eval's arithmetic differently in the two kernels.
#pragma once
#include "paint.slang"

typealias PglPaint = Grain;
static const uint kPaintKindPackage = 0x80u;

float4 pglPaintColor(uint2 pos) {
#if PGL_PAINT_FORM == 1
    return gR.paintProduct.Load(int3(int2(pos), 0));
#else
    return pglRoundHalf(PglPaint.eval(gR.paintParams[0], float2(pos) + 0.5));
#endif
}

Paint pglPaint(Paint p, uint2 pos) {
    if ((p.flags & 255u) != kPaintKindPackage) return p;
    float4 c = pglPaintColor(pos) * p.color;
    p.color = c;
    // fixed.h's to_fixed, floor(c * 2^24 + 0.5), in float32: c * 2^24 is exact, and so is its fraction.
    float4 s = c * 16777216.0;
    uint4 t = uint4(s);
    p.fixed = t + uint4(s - float4(t) >= float4(0.5));
    return p;
}
