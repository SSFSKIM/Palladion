// How a see-through fragment goes over the view's part of the shutter, where that follows from no matrix (moves.slang's changes()): of a surface that
// changes its shape and of a copy, whose places say it. Beside the fragments, for apart.slang: a word for each of the pixels' own places (fragments.slang),
// and of the others in the pool the word after the link.
#pragma once
#include "way_of.slang"
#include "copy_way.slang"
[SpecializationConstant] const bool kWays = false;  // for the frames that have some
struct ThroughWays {  // cpp's shutter_glass.cpp; in the push the glyphs' place
    uint* near;             // the word of place `at` is near[at / 4]
    uint* shapeOf;          // [draw]: one more than its place in `shapes`; 0: a matrix says how it goes; ~0: its copies' places do
    ChangingShape* shapes;
    Ends* ends;             // of copies, one for all
    Place* from;            // theirs at the two ends
    Place* to;
    float ahead;            // shape.slang's
    float scale;
};
static uint sWay = 0u;
ThroughWays* throughWays() { return (ThroughWays*)gScene.glyphs; }
bool putAt(Ends* ends, Place at, float3 p, inout float3 to) {
    const Axes a = axesOf(at);
    if (all(a.x == 0.0) && all(a.y == 0.0) && all(a.z == 0.0)) return false;  // it isn't there then
    to = corner(a, p) + centre(ends, at);
    return true;
}
// None: 0. What stands still has its signs (distinct.slang's kRests).
uint throughWay(uint triangle, float2 place, float2 size) {
    ThroughWays* ways = throughWays();
    const Chunk chunk = chunkAt(triangle);
    const uint shape = ways->shapeOf[chunk.draw];
    if (shape == 0u) return 0u;
    float4 from, to;
    if (shape == ~0u) {
        uint own;
        const Corners t = cornersIn(triangle, chunk, placeOf(gScene.runs, chunk.places, chunk.place, gScene.step), own);
        // Where the pixel's middle is outside the triangle the point is one of its plane's near by.
        float3 w = max(t.shares(place, size), 0.0);
        w /= max(w.x + w.y + w.z, 1e-20);
        const float3 p = t.point(w);
        const Place a = ways->from[chunk.place], b = ways->to[chunk.place];
        float3 first = placeOf(gScene.runs, chunk.places, chunk.place, gScene.step).point(p), last = first;
        if (ways->ahead != 0.0) quarter(ways->ends, ways->ahead, a, b, p, first, last);
        else putAt(ways->ends, a, p, first), putAt(ways->ends, b, p, last);
        from = atEnd(ways->ends->from, first), to = atEnd(ways->ends->to, last);
    } else {
        const Way way = wayOf(ways->shapes[shape - 1u], chunk.indices / 3u + (triangle & ((1u << gScene.bits) - 1u)), place, size);
        from = way.from, to = way.to;
    }
    const float2 v = clamp((to.xy / max(to.z, 1e-3) - from.xy / max(from.z, 1e-3)) * ways->scale, -8192.0, 8192.0);
    return all(v == 0.0) ? 0x80008000u : packHalf2(v.x, v.y);
}
void keepWay(uint* node, uint at) {
    if (node != nullptr) node[1] = sWay;
    else throughWays()->near[at / 4u] = sWay;
}
