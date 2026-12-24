// N5: the colour at a depth in an edge, for every paint that has one: the same bits as `edge_colour` of coverage2d's
// paint.cpp. `coverage2d_paint.slang` includes it, after `List`.
#pragma once

// t is -1/2 where the edge begins in the light, 0 on the border and 1/2 where it ends; a pixel covers `stretch` of it. The
// list's place is t `per` + `start`, and up to a stretch of `plain` of it a pixel shows the colour at its middle. `grain`:
// what moves t on the border, less and less up to the edge's ends.
struct EdgeEnds {
    float per, start, plain;
};
float4 edgeColour(List list, EdgeEnds ends, float t, float stretch, float grain) {
    if (t > -0.5f && t < 0.5f) t = t + grain * (1.0f - (4.0f * t) * t);
    const float at = t * ends.per + ends.start, extent = stretch * ends.per;
    if (extent <= ends.plain || at >= 1.0f + 0.5f * extent || at <= -(0.5f * extent)) {
        float4 c;
        if (list.plain(at, c)) return c;
    }
    return list.mean(at, max(extent, asfloat(0x35800000u)));  // 2^-20
}
