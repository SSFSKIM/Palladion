// A view's lines (lines_draw.slang) laid over what lies behind them, without who asks: what a picture of them keeps of a pixel,
// and what a place's light is under it. lines_over.slang lays them over a view's samples, regions/shutter.slang over a shutter's.
#pragma once
#include "palladion/light_colour.slang"
#include "its_own.slang"
struct LinesSeen {      // cpp's abi.h
    DescriptorHandle<Texture2D<float4>> light[2], more[2];  // of the lines that are light, and of those that are shown as they are
    uint pictures, pad;  // a bit for each that there is; and kLinesLater
};
// The resolve leaves them, of the pixels without a list, to the pass that lays the cards over what it has stored (pixels.slang's csCardsOver).
static const uint kLinesLater = 4u;
struct LineSpot {
    float3 light;  // of all that the pixel gets in this step: light, or what is shown
    float cover;   // how much it hides of what is seen there, of the pixel and the time
    float takes;   // of the part of the pixel that a look develops: its whole cover, also where what is seen comes from before it
    float sent;    // how much of that part its own light has: what the cards before it, which are shown as they are, let through
    float area;    // of the pixel, what it touches in the whole shutter
    float much;    // how much of it is in this step, of what each would have if all had the same
    float high;    // how much longer than the mean the places see it that see it longest
    float away;    // its distance along the view
    float z;       // the raster's depth
};
// `l` and `m` as fsLine leaves them, `m` each times the area.
LineSpot lineSpot(float4 l, float4 m) {
    LineSpot o;
    o.z = 0.0;
    o.light = min(l.rgb, 65504.0), o.cover = o.takes = min(l.a, 1.0), o.sent = 1.0, o.area = min(m.a, 1.0);
    o.high = clamp(m.x / m.a, 1.0, 2.0), o.much = max(m.y / m.a, 1e-3);
    o.away = max(m.z / m.a, 1e-6);
    return o;
}
// Of a view's; false where there is nothing.
bool lineSpot(LinesSeen* seen, uint which, int2 p, out LineSpot o) {
    o = (LineSpot)0;
    if ((seen->pictures >> which & 1u) == 0u) return false;
    const float4 m = seen->more[which].Load(int3(p, 0));
    if (m.a <= 0.0) return false;
    o = lineSpot(seen->light[which].Load(int3(p, 0)), m);
    return true;
}
// A place's light s with its C: how much of it the picture lacks, by x / (1 + x) for the look, which is not known here.
float lookTakes(float s, float c) { return s > 0.0 ? s * s * s / (c + s * s) : 0.0; }
float lookGives(float s, float c) { return s > 0.0 ? c * s / (c + s * s) : 0.0; }
// What one that is shown takes for the light that stands in the air before it: that light with its cover, how much of it is
// sent where the cover is not (C), and what is then shown.
struct LineInAir { float3 light; float weight, sent; float3 shown; };
// Over a place's O, W, S and C. `all_`: of the whole shutter's, what this picture has of it (LineSpot's `much`).
void lineLaid(uint which, LineSpot l, float all_, LineInAir air, inout float3 O, inout float W, inout float3 S, inout float C) {
    const float4 before = float4(O, W);
    const float behind = lightLuminance(S), sentBehind = C > 0.0 ? C : W * behind;
    float3 shown = float3(0), light = l.light;
    float weight = l.takes * l.sent, sent = l.sent;
    if (which == 1u) shown = air.shown, light = air.light, weight = air.weight, sent = air.sent;
    const float own = lightLuminance(light);
    // As the whole shutter has it, at the places that it touches and at the others.
    const float all = all_ * l.area, hides = min(l.cover / all, 1.0), adds = own / all;
    const float ramps = saturate(2.0 - 2.0 / l.high);  // of what it touches, the share where it comes and goes; the rest sees the most of it
    const float3 times = l.high * float3(1.0, 0.2113, 0.7887), parts = float3(1.0 - ramps, 0.5 * ramps, 0.5 * ramps);
    float gives = 0.0, takes = 0.0;
    [ForceUnroll] for (uint i = 0; i < 3; ++i) {
        const float left = 1.0 - min(hides * times[i], 1.0), more = adds * times[i];
        const float s = left * behind + more, c = left * sentBehind + sent * more;
        gives += parts[i] * lookGives(s, c), takes += parts[i] * lookTakes(s, c);
    }
    gives = lerp(lookGives(behind, sentBehind), gives, l.area), takes = lerp(lookTakes(behind, sentBehind), takes, l.area);
    const float sum = gives + takes;  // of its light; and the cover from which that gives the same picture
    const float whole = takes > 1e-20 ? min(gives / takes * sum, 1.0) * sum : sum;
    C = max(sentBehind + all_ * (whole - sentBehind), 0.0);
    O = (1.0 - l.cover) * O, W = (1.0 - l.takes) * W + weight, S = (1.0 - l.cover) * S + light;
    if (which == 1u) {
        // One that hides nothing lies over the rest as `screen` does.
        const float3 left = 1.0 - saturate(shown - l.cover);
        const float dim = dot(left, float3(1.0 / 3.0));  // light keeps its colour
        O = shown + left * O, W *= dim, S *= dim, C *= dim * dim;
        overItsOwn(S, C, before, float4(O, W));
    }
}
