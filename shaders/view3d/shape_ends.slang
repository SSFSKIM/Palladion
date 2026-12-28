// What a draw that changes its shape is drawn and worked out with (cpp's view3d::DrawEnds): shape.slang's raster, and bent.slang.
#pragma once
#include "row_stands.h.slang"
struct Ends {
    float4 clip[4];         // the draw's matrix to clip, column after column
    float4 from[4], to[4];  // object space to (x px, y px, 1, depth) times w
    float3 originHigh;      // of copies: all three from the scene's space about this origin, and whether the view turns front faces round
    uint mirrored;
    float3 originLow;
    uint extent;  // the raster target: width | height << 16
};
struct Place { float turn[9], high[3], low[3]; uint word; };  // places.slang's
// Where a copy stands about the origin; `there`: false where it is nowhere at that step.
Stands standsIn(Ends* ends, Place at, out bool there) {
    Stands s;
    s.x = float3(at.turn[0], at.turn[1], at.turn[2]), s.y = float3(at.turn[3], at.turn[4], at.turn[5]), s.z = float3(at.turn[6], at.turn[7], at.turn[8]);
    precise float3 high = float3(at.high[0], at.high[1], at.high[2]) - ends->originHigh;
    precise float3 low = float3(at.low[0], at.low[1], at.low[2]) - ends->originLow;
    precise float3 middle = high + low;
    s.at = middle;
    there = any(s.x != 0.0) || any(s.y != 0.0) || any(s.z != 0.0);
    return s;
}
float3 cornerIn(Stands s, float3 p) { return s.x * p.x + s.y * p.y + s.z * p.z + s.at; }
// Whether an axis has turned by more than five degrees: up to there the parabola below has it within a thousandth of its length.
bool turned(float3 a, float3 b) {
    const float along = dot(a, b);
    return along <= 0.0 ? any(a != 0.0) && any(b != 0.0) : along * along < 0.9924 * dot(a, a) * dot(b, b);
}
// Where a copy stands at the end of the shutter that lies as far past `next` as that does past `now`: on the parabola through all three, but what
// turns goes on round.
Stands atEndOf(Stands now, Stands next, Stands other) {
    Stands o;
    o.at = 3.0 * (next.at - now.at) + other.at;
    o.x = 3.0 * (next.x - now.x) + other.x, o.y = 3.0 * (next.y - now.y) + other.y, o.z = 3.0 * (next.z - now.z) + other.z;
    if (turned(now.x, next.x) || turned(now.y, next.y) || turned(now.z, next.z)) {
        const Stands on = between(now, next, 2.0);
        o.x = on.x, o.y = on.y, o.z = on.z;
    }
    return o;
}
// A copy at the view's step and at the shutter's two ends. `quarters`: its places are those at the shutter's quarters, and not at its ends. One that is
// not there at such a step goes as it does on the other side, or stays. False where it isn't in the view.
struct CopyWay { Stands now, first, last; };
bool wayOfCopy(Ends* ends, Place* now, Place* from, Place* to, uint place, bool quarters, out CopyWay way) {
    bool there, had, has;
    way.now = way.first = way.last = standsIn(ends, now[place], there);
    if (!there) return false;
    Stands before = standsIn(ends, from[place], had), after = standsIn(ends, to[place], has);
    if (!quarters) {
        if (had) way.first = before;
        if (has) way.last = after;
        return true;
    }
    if (!had && !has) return true;
    if (!had) before = between(way.now, after, -1.0);
    if (!has) after = between(way.now, before, -1.0);
    way.first = atEndOf(way.now, before, after), way.last = atEndOf(way.now, after, before);
    return true;
}
