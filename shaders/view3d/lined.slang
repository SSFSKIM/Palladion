// What a pixel gets of the lines of a frame whose shutter is looked up in few views, from the pictures of them for each quarter of the shutter
// (lines_lay.slang, cpp's lines_tiles.h): for the picture's kernels (regions/shutter.slang) and for what its glow begins from (loop/finish_light.slang).
#pragma once
#include "lines.h.slang"
#include "lines_laid.slang"

// The pictures that there may be: of the lines that are light, of those that are shown as they are, and of strands, which are light.
static const uint kLined = 3u;
bool linedShown(uint which) { return which == 1u; }
static const uint LINED_PARALLEL = 1u, LINED_CARDS = 2u;  // lines of sight are parallel; there are cards that are read as pictures
#ifdef AIRED
#include "air_quarter.slang"
typedef uint4 LinedQuarter;
float linedCover(uint4 v) { return unpackHalf2(v.y).y; }
#else
typedef float4 LinedQuarter;
float linedCover(float4 v) { return v.a; }
#endif
struct LinedRef {  // cpp's lines_tiles.h
    DescriptorHandle<Texture2D<LinedQuarter>> light[kLined * LINE_PARTS];
    DescriptorHandle<Texture2D<float4>> more[kLined];
    DescriptorHandle<Texture2D<float4>> glow[2];  // the light round those that glow (lines_glow.slang): of the lines that are light, and of those that are shown
    uint pictures, flags;  // a bit for each that there is, and from LINED_GLOWS on for each of the last two; LINED_…
};
static const uint LINED_GLOWS = 8u;
// What a pixel has of each of them; and how much of it lies behind what is transparent there.
// What the pixel shows of what lies before them, for that they hide nothing of: light, shown and lit (compose_step.slang's O, W and S); and how much it lets through.
struct LinedFront { float4 ow; float3 s; float through; };
struct LinedHere {
    LineSpot of[kLined];
    float behind[kLined];
    LinedFront front;
    float3 glow[2];
    float glowAway;  // how far away the lines are that have the second of them, under 0 where it lies behind what is transparent (lines_glow.slang)
#ifdef AIRED
    LineInAir air[kLined];
#endif
    bool lines, any;  // whether it has some of a line; and that or light round one
};
// How far away they are there, all in all; or where there is but light round some, those.
float awayOf(LinedHere here) {
    float2 sum = float2(0.0);
    [ForceUnroll] for (uint which = 0; which < kLined; ++which) sum += here.of[which].area * float2(here.of[which].away, 1.0);
    return here.lines ? sum.x / max(sum.y, 1e-20) : abs(here.glowAway);
}
// How much of them all lies behind what is transparent there.
float behindOf(LinedHere here) {
    float2 sum = float2(0.0);
    [ForceUnroll] for (uint which = 0; which < kLined; ++which) sum += here.of[which].area * float2(here.behind[which], 1.0);
    return here.lines ? sum.x / max(sum.y, 1e-20) : here.glowAway < 0.0 ? 1.0 : 0.0;
}
// What pixel `p` of the picture has of one of them in the part of the shutter from during.x to during.y, 0 to 1; false, and of no area, where that
// is nothing. What lies over the picture may be there for that part alone. `behind`: how much of it lies behind what is transparent there.
bool lineSpot(LinedRef* seen, uint which, int2 p, float2 during, out LineSpot o, out float behind, out LineInAir air) {
    air = (LineInAir)0;
    o = (LineSpot)0, behind = 0.0;
    if ((seen->pictures >> which & 1u) == 0u) return false;
    const float4 m = seen->more[which].Load(int3(p, 0));
    if (m.a <= 0.0) return false;
    behind = saturate(m.y / m.a);
    const float one = 1.0 / float(LINE_PARTS), lasts = max(during.y - during.x, 1e-3);
    float4 l = float4(0), whole = float4(0);
    [ForceUnroll] for (uint q = 0; q < LINE_PARTS; ++q) {
        const float share = max(min(during.y, one * float(q + 1u)) - max(during.x, one * float(q)), 0.0) / lasts;
        const LinedQuarter v = seen->light[LINE_PARTS * which + q].Load(int3(p, 0));
#ifdef AIRED
        const float4 its = quarterPicture(v);
        const float3 other = quarterOther(v);
        const float2 shares = quarterShares(v);
        air.light += share * (linedShown(which) ? other : its.rgb);
        air.shown += share * (linedShown(which) ? its.rgb : other);
        air.weight += share * its.a * shares.x;
        air.sent += share * lightLuminance(linedShown(which) ? other : its.rgb) * shares.y;
#else
        const float4 its = v;
#endif
        whole += its * one, l += its * share;
    }
#ifdef AIRED
    air.sent /= max(lightLuminance(air.light), 1e-20);
#endif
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
    to.lines = false, to.front = { float4(0.0), float3(0.0), 1.0 }, to.glowAway = 0.0;
    [ForceUnroll] for (uint which = 0; which < kLined; ++which) {
        LineInAir air;
        to.lines = lineSpot(seen, which, p, during, to.of[which], to.behind[which], air) || to.lines;
#ifdef AIRED
        to.air[which] = air;
#endif
    }
    to.any = to.lines;
    [ForceUnroll] for (uint which = 0; which < 2u; ++which) {
        to.glow[which] = float3(0.0);
        if ((seen->pictures >> (LINED_GLOWS + which) & 1u) == 0u) continue;
        const float4 its = seen->glow[which].Load(int3(p, 0));
        to.glow[which] = its.rgb;
        if (any(its.rgb > 0.0)) to.any = true, to.glowAway = which == 1u ? its.a : 0.0;
    }
    return to;
}
// All over an O, W, S and C, the farthest first, and the light round them under them all; returns how much of what is behind them they leave. What lies before them
// is taken off for that.
float linesLaid(LinedHere all_, inout float3 O, inout float W, inout float3 S, inout float C) {
    float left = 1.0;
    const float4 front = clamp(all_.front.ow, float4(0.0), max(float4(O, W), 0.0));
    const float3 frontS = clamp(all_.front.s, float3(0.0), max(S, 0.0));
    const float own = lightLuminance(frontS);
    O -= front.xyz, W -= front.w, S -= frontS;
    if (C > 0.0) C = max(C - own * (W + front.w) - lightLuminance(S) * front.w, 0.0);  // which goes by both together
    // Of the pixel they leave a line as much as they don't cover themselves: with more its light would count for more than all there is.
    [ForceUnroll] for (uint which = 0; which < kLined; ++which) all_.of[which].sent = max(all_.of[which].sent - front.w, 0.0);
    [ForceUnroll] for (uint which = 0; which < 2u; ++which) {
        if (all(all_.glow[which] <= 0.0)) continue;
        LineSpot l = (LineSpot)0;
        l.light = all_.glow[which], l.sent = max(1.0 - front.w, 0.0), l.area = l.much = l.high = l.away = 1.0;
        // What is shown as it is is white at the most, and lies over the rest as `screen` does: over what is there, and before both is what lets so much through.
        const float through = which == 1u ? max(all_.front.through, 1e-3) : 1.0, by = 1.0 / through;
        if (which == 1u) l.light = saturate(by * l.light);
        O *= by, W *= by, S *= by, C *= by * by;
        lineLaid(which, l, 1.0, { float3(0), 0.0, 0.0, l.light }, O, W, S, C);
        O *= through, W *= through, S *= through, C *= through * through;
    }
    [loop] for (uint k = 0; k < kLined; ++k) {
        uint far = 0u;
        float most = 0.0;
        LineSpot l = (LineSpot)0;
        [ForceUnroll] for (uint which = 0; which < kLined; ++which)
            if (all_.of[which].area > 0.0 && all_.of[which].away > most) far = which, most = all_.of[which].away, l = all_.of[which];
        if (most <= 0.0) break;
        [ForceUnroll] for (uint which = 0; which < kLined; ++which) all_.of[which].area = which == far ? 0.0 : all_.of[which].area;
        left *= 1.0 - l.cover;
#ifdef AIRED
        const LineInAir air = all_.air[far];
        const bool shown = linedShown(far) || any(air.shown > 0.0);
#else
        const LineInAir air = { float3(0), 0.0, 0.0, l.light };
        const bool shown = linedShown(far);
#endif
        lineLaid(shown ? 1u : 0u, l, 1.0, air, O, W, S, C);
    }
    C += own * (W + front.w) + lightLuminance(S) * front.w;
    O += front.xyz, W += front.w, S += frontS;
    return left;
}
