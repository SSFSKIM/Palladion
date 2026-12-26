// What a pixel gets of the lines of a frame whose shutter is looked up in few views (lines_draw.slang, with THREADS), from the
// pictures that engine.shutter's nodes draw of them (cpp's lines_step.h): for the picture's kernels (regions/shutter.slang) and for what
// its glow begins from (loop/finish_light.slang).
#pragma once
#include "lines.h.slang"
#include "lines_laid.slang"

struct LinedRef {
    DescriptorHandle<Texture2D<float4>> light[2 * LINE_PARTS], more[2];  // of the lines that are light, and of those that are shown as they are
    uint pictures, parallel;  // a bit for each that there is; and whether lines of sight are parallel
    DescriptorHandle<Texture2DMS<float>> depth;  // of the first view's samples, while the picture is made
};
// What pixel `p` of the picture has of one of them in the whole shutter; false, and of no area, where that is nothing.
bool lineSpot(LinedRef* seen, uint which, int2 p, out LineSpot o) {
    o = (LineSpot)0;
    if ((seen->pictures >> which & 1u) == 0u) return false;
    const float4 m = seen->more[which].Load(int3(p, 0));
    if (m.a <= 0.0) return false;
    float4 l = float4(0);
    [ForceUnroll] for (uint q = 0; q < LINE_PARTS; ++q) l += seen->light[LINE_PARTS * which + q].Load(int3(p, 0)) / float(LINE_PARTS);
    o = lineSpot(l, m);
    return true;
}
// Both over an O, W, S and C, the farther first; returns how much of what is behind them they leave.
float linesLaid(LineSpot light, LineSpot drawn, inout float3 O, inout float W, inout float3 S, inout float C) {
    const uint far = light.area > 0.0 && (drawn.area <= 0.0 || light.away >= drawn.away) ? 0u : 1u;
    float left = 1.0;
    [ForceUnroll] for (uint k = 0; k < 2u; ++k) {
        const uint which = k ^ far;
        LineSpot l = light;
        if (which == 1u) l = drawn;
        if (l.area <= 0.0) continue;
        l.cover = min(l.cover * l.much, 1.0);  // of what the pixel shows, how much is of what they hide
        left *= 1.0 - l.cover;
        lineLaid(which, l, 1.0, { float3(0), 0.0, 0.0, l.light }, O, W, S, C);
    }
    return left;
}
