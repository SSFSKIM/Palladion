// engine.world_light: the lamps' light on each layer that is lit (C4; world_layout.h, RUN_WORDS;
// docs/doperpowers/specs/2026-12-28-c4-light-in-drawn-worlds-design.md).
//   lightCorners  at the corners of its tiles of eight pixels
//   lightTiles    which tiles those can't answer for
//   lightFine     how fine these are asked, so that all of them find room
//   lightInside   their cells
#include "../../cpp/render/world2d/include/palladion/render/world2d/world_layout.h"
#include "../tier1/half16.slang"

struct Light2d {
    uint4* table;
    uint* light;
    uint* list;      // the dispatch of lightInside: three words, and how many tiles; then the tiles
    uint runs;
    uint tiles;
    uint corners;
    uint columns;    // groups in a row of the dispatch
    uint firstCell;  // FrameLight::first_cell, and how many there are
    uint cells;
};
[[vk::push_constant]] ConstantBuffer<Light2d> g;

static const uint kLists = 4u;
uint4* runOf(uint k) { return g.table + 1u + (LAMP_WORDS / 4u) * g.table[0].w + (RUN_WORDS / 4u) * k; }
// The last run that begins at `i` or before: of the tiles, or of the corners.
uint runAt(uint i, bool corner) {
    uint low = 0u, high = g.runs;
    while (high - low > 1u) {
        const uint mid = (low + high) / 2u;
        const uint4 at = runOf(mid)[1];
        if ((corner ? at.w : at.z) <= i) low = mid;
        else high = mid;
    }
    return low;
}
float3 placeOf(uint4* R, float2 q) {
    const float4 v = asfloat(R[RUN_PLACE / 4]) * q.x + asfloat(R[RUN_PLACE / 4 + 1]) * q.y + asfloat(R[RUN_PLACE / 4 + 2]);
    return v.xyz * (1.0f / max(v.w, 1e-6f));  // where a plane's horizon is, and past it, far away
}
float3 arrives(uint4* R, float3 at) {
    const uint4 normal = R[RUN_NORMAL / 4];
    const float3 n = asfloat(normal.xyz);
    float3 sum = asfloat(g.table[0].xyz);
    for (uint mask = R[RUN_LAMPS / 4].x; mask != 0u; mask &= mask - 1u) {
        uint4* L = g.table + 1u + (LAMP_WORDS / 4u) * firstbitlow(mask);
        const uint4 stands = L[0];
        const float4 gives = asfloat(L[1]);
        const float3 way = stands.w != 0u ? asfloat(stands.xyz) : asfloat(stands.xyz) - at;
        const float d2 = dot(way, way), c = dot(n, way) * (1.0f / sqrt(max(d2, 1e-12f)));
        const float face = normal.w != 0u ? 0.5f + 0.5f * c : max(c, 0.0f);
        sum += gives.xyz * (face * (1.0f / (1.0f + (stands.w != 0u ? 0.0f : d2 * gives.w))));
    }
    return sum;
}
uint2 packed3(float3 v) {
    v = min(v, float3(65504.0f));
    return uint2(packHalf2(v.x, v.y), packHalf2(v.z, 0.0f));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void lightCorners(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint i = 64u * (group.y * g.columns + group.x) + lane;
    if (i < 4u) g.light[i] = 0u, g.list[i] = 0u;
    if (i >= g.corners) return;
    uint4* R = runOf(runAt(i, true));
    const uint4 run = R[0], in = R[1];
    const uint own = i - in.w, row = run.z + 1u;
    const float2 q = 8.0f * (float2(int2(run.xy)) + float2(float(own % row), float(own / row))) - 0.5f;
    ((uint2*)(g.light + in.y))[own] = packed3(arrives(R, placeOf(R, q)));
}

float2 tileFrom(uint4 run, uint own) { return 8.0f * (float2(int2(run.xy)) + float2(float(own % run.z), float(own / run.z))) - 0.5f; }

[shader("compute")]
[numthreads(64, 1, 1)]
void lightTiles(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint i = 64u * (group.y * g.columns + group.x) + lane;
    if (i >= g.tiles) return;
    uint4* R = runOf(runAt(i, false));
    const uint4 run = R[0], in = R[1];
    const uint own = i - in.z;
    const float2 q = tileFrom(run, own) + 4.0f;
    // Between the corners the light bends by about an eighth of the square of the tile's side over the lamp's distance.
    const float3 at = placeOf(R, q), x = placeOf(R, q + float2(4.0f, 0.0f)) - at, y = placeOf(R, q + float2(0.0f, 4.0f)) - at;
    const float side2 = 4.0f * max(dot(x, x), dot(y, y));
    bool asks = false;
    for (uint mask = R[RUN_LAMPS / 4].x; mask != 0u; mask &= mask - 1u) {
        const uint4 stands = g.table[1u + (LAMP_WORDS / 4u) * firstbitlow(mask)];
        const float3 way = asfloat(stands.xyz) - at;
        asks = asks || (stands.w == 0u && dot(way, way) < 36.0f * side2);
    }
    uint word = 0u;
    if (asks) {
        uint before;
        InterlockedAdd(g.list[3], 1u, before);
        g.list[kLists + before] = i;
        word = before + 1u;
    }
    g.light[in.x + own] = word;
}

[shader("compute")]
[numthreads(1, 1, 1)]
void lightFine() {
    const uint asked = g.list[3];
    uint fine = 0u;
    while (fine < 3u && uint64_t(asked) * (64u >> (2u * fine)) > uint64_t(g.cells)) ++fine;
    g.light[LIGHT_FINE] = fine, g.light[LIGHT_CELLS] = g.firstCell, g.light[LIGHT_ASKED] = asked;
    const uint rows = asked == 0u ? 0u : (asked - 1u) / 65535u + 1u;
    g.list[0] = rows == 0u ? 0u : (asked - 1u) / rows + 1u, g.list[1] = rows, g.list[2] = 1u;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void lightInside(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint k = group.y * g.list[0] + group.x, side = 8u >> g.light[LIGHT_FINE];
    if (k >= g.list[3] || lane >= side * side) return;
    const uint i = g.list[kLists + k];
    uint4* R = runOf(runAt(i, false));
    const float wide = 8.0f / float(side);
    const float2 q = tileFrom(R[0], i - R[1].z) + wide * (float2(float(lane % side), float(lane / side)) + 0.5f);
    ((uint2*)(g.light + g.firstCell))[k * side * side + lane] = packed3(arrives(R, placeOf(R, q)));
}
