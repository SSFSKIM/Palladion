// How a kernel reads a cover (engine.cover2d; world_layout.h, COVER_ENDS): how much light a drawing stops on the average over a place of it.
#pragma once
#include "../../cpp/render/world2d/include/palladion/render/world2d/world_layout.h"

uint2 coverSide(uint2 logs, uint level) { return uint2(1u) << (max(logs, uint2(level)) - level); }
uint coverMeans(uint2 logs, uint level) {  // the word where that level begins
    uint at = 0u;
    for (uint j = 0u; j < level; ++j) {
        const uint2 side = coverSide(logs, j);
        at += (side.x * side.y + 1u) >> 1;
    }
    return at;
}
uint coverEnds(uint2 logs, uint level) {
    uint at = coverMeans(logs, max(logs.x, logs.y) + 1u);
    for (uint j = COVER_ENDS; j < level; ++j) {
        const uint2 side = coverSide(logs, j);
        at += side.x * side.y;
    }
    return at;
}
float coverCell(uint* level, int2 side, int2 c) {
    if (any(c < 0) || any(c >= side)) return 0.0f;
    const uint i = uint(c.y * side.x + c.x), w = level[i >> 1];
    return float((i & 1u) != 0u ? w >> 16 : w & 0xFFFFu) * (1.0f / 65535.0f);
}
// About a place, by cells of one level and a parabola through them.
float coverSmooth(uint* cover, uint2 logs, uint level, float2 p) {
    const float2 q = p * exp2(-float2(min(uint2(level), logs)));
    const int2 c = int2(floor(q)), side = int2(coverSide(logs, level));
    if (any(c < -1) || any(c > side)) return 0.0f;
    const float2 f = q - float2(c);
    const float3 x = float3(0.5f * (1.0f - f.x) * (1.0f - f.x), 0.75f - (f.x - 0.5f) * (f.x - 0.5f), 0.5f * f.x * f.x);
    const float3 y = float3(0.5f * (1.0f - f.y) * (1.0f - f.y), 0.75f - (f.y - 0.5f) * (f.y - 0.5f), 0.5f * f.y * f.y);
    uint* cells = cover + coverMeans(logs, level);
    float v = 0.0f;
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) v += x[i] * y[j] * coverCell(cells, side, c + int2(i - 1, j - 1));
    return v;
}
// Over a disc `wide` cells across. What cells and their parabola spread, a third of their square, is what the disc does, a sixteenth of its.
float coverAt(uint* cover, uint2 logs, float2 p, float wide) {
    const float cell = clamp(0.4330127f * wide, 1.0f, float(1u << max(logs.x, logs.y))), level = log2(cell);
    const uint low = min(uint(level), max(logs.x, logs.y));
    const float part = (cell * cell * exp2(-2.0f * float(low)) - 1.0f) * (1.0f / 3.0f);
    const float a = coverSmooth(cover, logs, low, p);
    return part < 1.0f / 256.0f || low == max(logs.x, logs.y) ? a : lerp(a, coverSmooth(cover, logs, low + 1u, p), min(part, 1.0f));
}
// The least and the most that lies between two of its places.
float2 coverBetween(uint* cover, uint2 logs, float2 low, float2 high) {
    const int2 whole = int2(uint2(1u) << logs);
    float2 ends = float2(1.0f, 0.0f);
    if (any(low < 0.0f) || any(high > float2(whole))) ends = float2(0.0f);
    const int2 a = clamp(int2(floor(low)), int2(0), whole - 1), b = clamp(int2(floor(high)), int2(0), whole - 1);
    uint level = COVER_ENDS;
    while (level < max(logs.x, logs.y) && any((b >> min(uint2(level), logs)) - (a >> min(uint2(level), logs)) > 2)) ++level;
    const uint2 by = min(uint2(level), logs), side = coverSide(logs, level);
    uint* cells = cover + coverEnds(logs, level);
    const int2 from = a >> by, to = b >> by;
    for (int y = from.y; y <= to.y; ++y)
        for (int x = from.x; x <= to.x; ++x) {
            const uint w = cells[uint(y) * side.x + uint(x)];
            ends = float2(min(ends.x, float(w & 0xFFFFu) * (1.0f / 65535.0f)), max(ends.y, float(w >> 16) * (1.0f / 65535.0f)));
        }
    return ends;
}
