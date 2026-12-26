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
// What pixel `p` of the picture has of one of them in the part of the shutter from during.x to during.y, 0 to 1; false, and of no area, where that
// is nothing. What lies over the picture may be there for that part alone.
bool lineSpot(LinedRef* seen, uint which, int2 p, float2 during, out LineSpot o) {
    o = (LineSpot)0;
    if ((seen->pictures >> which & 1u) == 0u) return false;
    const float4 m = seen->more[which].Load(int3(p, 0));
    if (m.a <= 0.0) return false;
    const float one = 1.0 / float(LINE_PARTS), lasts = max(during.y - during.x, 1e-3);
    float4 l = float4(0), whole = float4(0);
    [ForceUnroll] for (uint q = 0; q < LINE_PARTS; ++q) {
        const float4 its = seen->light[LINE_PARTS * which + q].Load(int3(p, 0));
        whole += its * one, l += its * (max(min(during.y, one * float(q + 1u)) - max(during.x, one * float(q)), 0.0) / lasts);
    }
    o = lineSpot(l, m);
    if (lasts > 0.999) return true;
    // Those that see it longest see it no longer than that: of what is there in that part they have the less, the more of it is.
    const float own = l.a + lightLuminance(l.rgb), all_ = whole.a + lightLuminance(whole.rgb);
    if (own <= 0.0) {
        o.area = 0.0;
        return false;
    }
    o.high = clamp(m.x / m.a * all_ / own, 1.0, 2.0);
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
