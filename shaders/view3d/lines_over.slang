// The picture of a view's lines (lines_draw.slang) laid over what lies behind them, at a sample. A line is narrower than the
// samples lie apart, so each of them gets the same: what the pixel's whole square sees of it. What a sample keeps is root I4's,
// means of its own whose light the composite develops: the light goes there as light, with the cover at which it was sent (C),
// and that is the part of the pixel that the line touches in the whole shutter. So a bright line neither frays at rest nor
// greys in motion, though each of the shutter's steps knows of the others only how the line moves in its own.
//
// With gRes, viewAir() and overItsOwn().
#pragma once
struct LinesSeen {      // cpp's abi.h
    DescriptorHandle<Texture2D<float4>> light[2], more[2];  // of the lines that are light, and of those that are shown as they are
    uint pictures, pad;  // a bit for each that there is
};
struct LineSpot {
    float3 light;  // of all that the pixel gets in this step: light, or what is shown
    float cover;   // how much it hides of what lies behind, of the pixel and the time
    float area;    // of the pixel, what it touches in the whole shutter
    float much;    // how much of it is in this step, of what each would have if all had the same
    float high;    // how much longer than the mean the places see it that see it longest
    float away;    // its distance along the view
    float z;       // the raster's depth
};
LineSpot lineAt(uint which, int2 p) {
    LineSpot o = (LineSpot)0;
    LinesSeen* seen = (LinesSeen*)gRes.lines;
    if (seen == nullptr || (seen->pictures >> which & 1u) == 0u) return o;
    const float4 m = seen->more[which].Load(int3(p, 0));
    if (m.a <= 0.0) return o;
    const float4 l = seen->light[which].Load(int3(p, 0));
    o.light = min(l.rgb, 65504.0), o.cover = min(l.a, 1.0), o.area = min(m.a, 1.0);
    o.high = clamp(m.x / m.a, 1.0, 2.0), o.much = max(m.y / m.a, 1e-3);
    AirHead* air = viewAir();
    o.away = max(m.z / m.a, 1e-6);
    o.z = air->depth.x + (air->perspective != 0u ? air->depth.y / o.away : air->depth.y * o.away);
    return o;
}
// The samples that see it: those whose solid surface doesn't lie before it. They have between them all that the pixel has.
uint lineSamples(inout LineSpot l, int2 p) {
    uint those = 0u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) those |= loadMS(gRes.opaqueDepth, p, int(s)) <= l.z ? 1u << s : 0u;
    if (those == 0u || those == 15u) return 15u;  // a thing that moves may hide it here and not where the line was looked for
    const float up = 4.0 / float(countbits(those));
    l.light *= up, l.cover = min(l.cover * up, 1.0), l.area = min(l.area * up, 1.0);
    return those;
}
// A place's light s with its C: how much of it the picture lacks, by x / (1 + x) for the look, which is not known here.
float lookTakes(float s, float c) { return s > 0.0 ? s * s * s / (c + s * s) : 0.0; }
float lookGives(float s, float c) { return s > 0.0 ? c * s / (c + s * s) : 0.0; }
// Over one sample's words.
void lineOn(uint which, LineSpot l, int2 p, inout uint4 w) {
    const float2 last = unpackHalf2(w.w);
    float3 O = float3(unpackHalf2(w.x), unpackHalf2(w.y).x), S = float3(unpackHalf2(w.z), last.x);
    float W = unpackHalf2(w.y).y;
    const float4 before = float4(O, W);
    const float behind = luminanceOfLight(S), sentBehind = last.y > 0.0 ? last.y : W * behind;
    float3 shown = float3(0), light = l.light;
    float weight = l.cover, sent = 0.0;
    if (which == 1u) {
        shown = l.light, light = float3(0), weight = 0.0;
        AirHead* air = viewAir();
        if (air->layers != 0u) {  // what stands in the air is seen through it
            const AirSum a = airSum(air, float2(p) + 0.5, l.away);
            light = l.cover * (a.light + a.adds), weight = l.cover * a.weight, sent = a.open;
            shown = shown * a.left + l.cover * a.plain;
            shown = l.cover * (1.0 - a.hides) + shown * a.hides;
        }
    } else {
        sent = 1.0;
    }
    const float own = luminanceOfLight(light);
    // As the whole shutter has it, at the places that it touches and at the others.
    const float all = l.much * l.area, hides = min(l.cover / all, 1.0), adds = own / all;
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
    const float C = takes > 1e-20 ? min(gives / takes * sum, 1.0) * sum : sum;
    float to = max(sentBehind + l.much * (C - sentBehind), 0.0);
    O = (1.0 - l.cover) * O, W = (1.0 - l.cover) * W + weight, S = (1.0 - l.cover) * S + light;
    if (which == 1u) {
        // One that hides nothing lies over the rest as `screen` does.
        const float3 left = 1.0 - saturate(shown - l.cover);
        const float dim = dot(left, float3(1.0 / 3.0));  // light keeps its colour
        O = shown + left * O, W *= dim, S *= dim, to *= dim * dim;
        overItsOwn(S, to, before, float4(O, W));
    }
    w = uint4(packHalf2(O.r, O.g), packHalf2(O.b, W), packHalf2(S.r, S.g), packHalf2(S.b, to));
}
void lineOver(uint which, LineSpot l, int2 p, inout uint4 words[4]) {
    if (l.area <= 0.0) return;
    const uint those = lineSamples(l, p);
    uint4 before = uint4(0), after = uint4(0);
    bool done = false;
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
        if ((those >> i & 1u) == 0u) continue;
        if (!done || any(before != words[i])) before = after = words[i], done = true, lineOn(which, l, p, after);  // most often all four are one
        words[i] = after;
    }
}

// A list's layers from the front, and the lines among them. What lies before a line is a stack of its own, which ends in what
// the line and all behind it come to.
struct LineWalk {
    LineSpot line[2];  // the nearer first
    uint which[2];
    Acc over[2];
    uint count, met;
};
static LineWalk gWalk;
void walkFrom(int2 p, uint s) {
    gWalk.count = gWalk.met = 0u;
    [ForceUnroll] for (uint k = 0; k < 2; ++k) {
        LineSpot l = lineAt(k, p);
        if (l.area <= 0.0 || (lineSamples(l, p) >> s & 1u) == 0u) continue;
        const bool first = gWalk.count == 1u && l.z > gWalk.line[0].z;
        if (first) gWalk.line[1] = gWalk.line[0], gWalk.which[1] = gWalk.which[0];
        const uint at = first ? 0u : gWalk.count;
        gWalk.line[at] = l, gWalk.which[at] = k, ++gWalk.count;
    }
}
void walkTo(inout Acc acc, float z) {
    while (gWalk.met < gWalk.count && gWalk.line[gWalk.met].z > z) {
        gWalk.over[gWalk.met++] = acc;
        const uint front = acc.front;
        acc = emptyAcc(), acc.front = front;
    }
}
