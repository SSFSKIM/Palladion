// The picture of a view's lines (lines_draw.slang) laid over what lies behind them, at a sample. A line is narrower than the
// samples lie apart, so each of them gets the same: what the pixel's whole square sees of it. What a sample keeps is root I4's,
// means of its own whose light the composite develops: the light goes there as light, with the cover at which it was sent (C),
// and that is the part of the pixel that the line touches in the whole shutter. So a bright line neither frays at rest nor
// greys in motion, though each of the shutter's steps knows of the others only how the line moves in its own.
//
// With gRes, viewAir(), and in gLineAir the air before the line that is shown, by whoever has one laid over anything.
#pragma once
#include "lines_laid.slang"
LineSpot lineAt(uint which, int2 p) {
    LineSpot o = (LineSpot)0;
    LinesSeen* seen = (LinesSeen*)gRes.lines;
    if (seen == nullptr || !lineSpot(seen, which, p, o)) return o;
    AirHead* air = viewAir();
    o.z = air->depth.x + (air->perspective != 0u ? air->depth.y / o.away : air->depth.y * o.away);
    return o;
}
bool linesLater() {
    LinesSeen* seen = (LinesSeen*)gRes.lines;
    return seen != nullptr && (seen->pictures & kLinesLater) != 0u;
}
// The samples that see it: those whose solid surface doesn't lie before it. They have between them all that the pixel has.
uint lineSamples(inout LineSpot l, int2 p) {
    uint those = 0u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) those |= loadMS(gRes.opaqueDepth, p, int(s)) <= l.z ? 1u << s : 0u;
    if (those == 0u || those == 15u) return 15u;  // a thing that moves may hide it here and not where the line was looked for
    const float up = 4.0 / float(countbits(those));
    l.light *= up, l.cover = l.takes = min(l.cover * up, 1.0), l.area = min(l.area * up, 1.0);
    return those;
}
// Over one sample's words.
void lineOn(uint which, LineSpot l, inout uint4 w) {
    const float2 last = unpackHalf2(w.w);
    float3 O = float3(unpackHalf2(w.x), unpackHalf2(w.y).x), S = float3(unpackHalf2(w.z), last.x);
    float W = unpackHalf2(w.y).y, C = last.y;
    LineInAir its = { float3(0), 0.0, 0.0, l.light };
    if (which == 1u) {
        AirHead* air = viewAir();
        if (air->layers != 0u) {  // what stands in the air is seen through it
            const AirSum a = gLineAir;
            its.light = l.cover * (a.light + a.adds), its.weight = l.cover * a.weight, its.sent = a.open;
            its.shown = l.light * a.left + l.cover * a.plain;
            its.shown = l.cover * (1.0 - a.hides) + its.shown * a.hides;
        }
    }
    lineLaid(which, l, l.much, its, O, W, S, C);
    w = uint4(packHalf2(O.r, O.g), packHalf2(O.b, W), packHalf2(S.r, S.g), packHalf2(S.b, C));
}
// Over the four's, and what it leaves of each.
void lineOver(uint which, LineSpot l, int2 p, inout uint4 words[4], inout float4 left) {
    if (l.area <= 0.0) return;
    const uint those = lineSamples(l, p);
    uint4 before = uint4(0), after = uint4(0);
    bool done = false;
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
        if ((those >> i & 1u) == 0u) continue;
        if (!done || any(before != words[i])) before = after = words[i], done = true, lineOn(which, l, after);  // most often all four are one
        words[i] = after, left[i] *= 1.0 - l.cover;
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
