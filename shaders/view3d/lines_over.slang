// The picture of a view's lines (lines_draw.slang) laid over what lies behind them. A place of the pixel sees a line for a share
// of the time, and different places for different shares: with the mean share and the largest the pixel is put together from
// values that are developed one by one and then added by their areas (I4). So a bright line neither frays at rest nor
// greys in motion.
//
// Where the picture is one of a shutter's steps the shares are of the whole shutter. A place that sees a line that moves in this
// step alone shows here all that the line does to it, as much more as there are steps, and the steps' mean is right; of many
// lines that pass a place one after another it is too bright. Before something lit, whose light the composite adds up over the
// steps, a line that moves gives its own to that: its smear is even within a pixel.
//
// With gRes, viewAir() and developed().
#pragma once
struct LinesSeen {      // cpp's abi.h
    DescriptorHandle<RWTexture2D<float4>> light[2], more[2];  // of the lines that are light, and of those that are shown as they are
    uint pictures, steps;  // a bit for each that there is; of the shutter
};
struct LineSpot {
    float3 light;  // of all that the pixel gets: light, or what is shown
    float cover;   // how much it hides of what lies behind, of the pixel and the time
    float area;    // of the pixel, for the time
    float share, most;  // of the time that the places it touches see it for, the mean and the largest
    float moves;        // how much of it can stay light
    float times;        // the most that a place shows of it here, which other steps then lack
    float z;       // the raster's depth
};
LineSpot lineAt(uint which, int2 p) {
    LineSpot o = (LineSpot)0;
    LinesSeen* seen = (LinesSeen*)gRes.lines;
    if (seen == nullptr || (seen->pictures >> which & 1u) == 0u) return o;
    const float4 m = seen->more[which].Load(p);
    if (m.a <= 0.0) return o;
    const float4 l = seen->light[which].Load(p);
    const float over = 1.0 / max(m.a, 1.0);
    o.light = l.rgb * over, o.cover = min(l.a * over, 1.0), o.area = min(m.a, 1.0);
    o.share = clamp(m.x / m.a, 1e-3, 1.0), o.most = clamp(m.y / m.a, o.share, 1.0);
    if (seen->steps > 1u) o.moves = saturate(m.y / m.a), o.most = o.share;
    o.times = min(float(seen->steps), 1.0 / o.share);
    AirHead* air = viewAir();
    const float d = max(m.z / m.a, 1e-6);
    o.z = air->depth.x + (air->perspective != 0u ? air->depth.y / d : air->depth.y * d);
    return o;
}
// Light L, which hides the share w of what is behind it, over the light S, which has the part W, and beside it O, shown as it is.
float3 linePlace(uint look, float3 O, float W, float3 S, float3 L, float w) {
    const float3 o = O * (1.0 - w), s = S * (1.0 - w) + L;
    const float all = saturate(W * (1.0 - w) + w);
    if (all >= 1.0) return developed(look, s);
    const float3 k = saturate(o / (1.0 - all));
    return o + (1.0 - k) * developed(look, s) + (all > 0.0 ? k * all * developed(look, s / all) : float3(0.0));
}
// The light of the pixel's places where the line is, developed: the mean over them. What is behind as above.
float3 lineMean(LineSpot l, float3 O, float W, float3 S, out float area) {
    const uint look = viewAir()->look;
    float share = l.share, high = min(l.most / l.share, 2.0);  // a mean under half of the largest is a part of a ramp
    area = l.area / share;
    float3 L = l.light / l.area * share;
    if (area > l.times) {  // more than one of them there
        const float many = area / l.times;
        L *= many, share = min(share * many, 1.0), high = lerp(1.0, high, 1.0 / many), area = l.times;
    }
    const float w = share * l.cover / l.area;
    const float ramps = saturate(2.0 * (1.0 - 1.0 / high));  // of what it touches, the share where it comes and goes; the rest sees the most of it
    if (ramps < 0.02) return linePlace(look, O, W, S, L, w);
    const float3 flat = linePlace(look, O, W, S, L * high, min(w * high, 1.0));
    const float a = high * 0.2113, b = high * 0.7887;
    return (1.0 - ramps) * flat + 0.5 * ramps * (linePlace(look, O, W, S, L * a, w * a) + linePlace(look, O, W, S, L * b, min(w * b, 1.0)));
}
void lineOver(uint which, LineSpot l, inout uint4 words[4]) {
    if (l.area <= 0.0) return;
    uint4 before = uint4(0), after = uint4(0);
    bool done = false;
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
        const uint4 w = words[i];
        if (!done || any(before != w)) {  // most often all four are one
            float3 O = float3(unpackHalf2(w.x), unpackHalf2(w.y).x), S = float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
            float W = unpackHalf2(w.y).y;
            if (which == 0u) {
                const float stays = l.moves * W, w = stays * l.cover;
                if (stays < 1.0) {
                    float area;
                    const float3 mean = lineMean(l, O, W, S, area);
                    area *= 1.0 - stays;
                    O = (1.0 - area) * O + area * mean, W *= 1.0 - area, S *= 1.0 - area;
                }
                O *= 1.0 - w, W = W * (1.0 - w) + w, S = S * (1.0 - w) + stays * l.light;
            } else {
                // One that hides nothing lies over the rest as `screen` does.
                const float3 left = (1.0 - l.cover) * (1.0 - saturate(l.light - l.cover));
                const float dim = dot(left, float3(1.0 / 3.0));  // light keeps its colour
                O = l.light + left * O, W *= dim, S *= dim;
            }
            before = w, after = uint4(packHalf2(O.r, O.g), packHalf2(O.b, W), packHalf2(S.r, S.g), packHalf2(S.b, 0.0)), done = true;
        }
        words[i] = after;
    }
}
// Its light as it is shown and its opacity, for a list of things that are seen through.
float4 lineAlone(uint which, LineSpot l) {
    if (which == 1u) return float4(l.light, l.cover);
    float area;
    const float3 mean = lineMean(l, float3(0.0), 0.0, float3(0.0), area);
    return float4(area * mean, l.cover);
}
