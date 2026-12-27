// What a pixel gets of the lines of a frame whose shutter is looked up in few views, from the pictures of them for each quarter of the shutter
// (lines_lay.slang, cpp's lines_tiles.h): for the picture's kernels (regions/shutter.slang) and for what its glow begins from (loop/finish_light.slang).
#pragma once
#include "lines.h.slang"
#include "lines_laid.slang"

// The pictures that there may be: of the lines that are light, of those that are shown as they are, and of strands, which are light.
static const uint kLined = 3u;
bool linedShown(uint which) { return which == 1u; }
static const uint LINED_PARALLEL = 1u, LINED_CARDS = 2u;  // lines of sight are parallel; there are cards that are read as pictures
struct LinedRef {  // cpp's lines_tiles.h
    DescriptorHandle<Texture2D<float4>> light[kLined * LINE_PARTS], more[kLined];
    uint pictures, flags;  // a bit for each that there is; LINED_…
};
// What a pixel has of each of them; and how much of it lies behind what is transparent there.
struct LinedHere { LineSpot of[kLined]; float behind[kLined]; bool any; };
// How far away they are there, all in all.
float awayOf(LinedHere here) {
    float2 sum = float2(0.0);
    [ForceUnroll] for (uint which = 0; which < kLined; ++which) sum += here.of[which].area * float2(here.of[which].away, 1.0);
    return sum.x / max(sum.y, 1e-20);
}
// What pixel `p` of the picture has of one of them in the part of the shutter from during.x to during.y, 0 to 1; false, and of no area, where that
// is nothing. What lies over the picture may be there for that part alone. `behind`: how much of it lies behind what is transparent there.
bool lineSpot(LinedRef* seen, uint which, int2 p, float2 during, out LineSpot o, out float behind) {
    o = (LineSpot)0, behind = 0.0;
    if ((seen->pictures >> which & 1u) == 0u) return false;
    const float4 m = seen->more[which].Load(int3(p, 0));
    if (m.a <= 0.0) return false;
    behind = saturate(m.y / m.a);
    const float one = 1.0 / float(LINE_PARTS), lasts = max(during.y - during.x, 1e-3);
    float4 l = float4(0), whole = float4(0);
    [ForceUnroll] for (uint q = 0; q < LINE_PARTS; ++q) {
        const float4 its = seen->light[LINE_PARTS * which + q].Load(int3(p, 0));
        whole += its * one, l += its * (max(min(during.y, one * float(q + 1u)) - max(during.x, one * float(q)), 0.0) / lasts);
    }
    o = lineSpot(l, m), o.much = 1.0;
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
LinedHere linedAt(LinedRef* seen, int2 p, float2 during) {
    LinedHere to;
    to.any = false;
    [ForceUnroll] for (uint which = 0; which < kLined; ++which) to.any = lineSpot(seen, which, p, during, to.of[which], to.behind[which]) || to.any;
    return to;
}
// All over an O, W, S and C, the farthest first; returns how much of what is behind them they leave.
float linesLaid(LinedHere all_, inout float3 O, inout float W, inout float3 S, inout float C) {
    float left = 1.0;
    [loop] for (uint k = 0; k < kLined; ++k) {
        uint far = 0u;
        float most = 0.0;
        LineSpot l = (LineSpot)0;
        [ForceUnroll] for (uint which = 0; which < kLined; ++which)
            if (all_.of[which].area > 0.0 && all_.of[which].away > most) far = which, most = all_.of[which].away, l = all_.of[which];
        if (most <= 0.0) break;
        [ForceUnroll] for (uint which = 0; which < kLined; ++which) all_.of[which].area = which == far ? 0.0 : all_.of[which].area;
        left *= 1.0 - l.cover;
        lineLaid(linedShown(far) ? 1u : 0u, l, 1.0, { float3(0), 0.0, 0.0, l.light }, O, W, S, C);
    }
    return left;
}
