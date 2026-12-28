// engine.world_light: the lamps' light on each layer that is lit (C4; world_layout.h, RUN_WORDS;
// docs/doperpowers/specs/2026-12-28-c4-light-in-drawn-worlds-design.md).
//   lightCorners  at the corners of its tiles of eight pixels
//   lightTiles    which tiles those can't answer for
//   lightFine     how fine these are asked, so that all of them find room
//   lightInside   their cells
#include "../../cpp/render/world2d/include/palladion/render/world2d/world_layout.h"
#include "../tier1/half16.slang"
#include "cover_read.slang"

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
    uint64_t* products;  // the covers
    uint casters;
    uint pad;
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

// -- what stands in a lamp's way --------------------------------------------------------------------------------------------
static const uint kPieces = 16u;  // of a lamp, where edges of two things or more lie before it
uint4* casterOf(uint k) { return runOf(g.runs) + (CASTER_WORDS / 4u) * k; }
// Where the way from a place to a lamp's goes through a caster's plane: cells of its cover, and how many of those there are to a length of the world across that plane. Not
// where that doesn't lie between the two, or one of them lies in it: what stands in the lamp's own plane holds it.
struct Crossing {
    bool between;
    float part;  // of the way: 0 at the place, 1 at the lamp; of one far away the length of it
    float2 cell;
    float cells;
    __init(uint4* C, float3 at, float3 stands, bool far) {
        const float4 plane = asfloat(C[CASTER_PLANE / 4]);
        const float here = dot(plane.xyz, at) + plane.w, there = dot(plane.xyz, stands) + (far ? 0.0f : plane.w);
        const float near = 1e-4f * (1.0f + abs(plane.w));
        between = here * there < 0.0f && abs(here) > near && abs(there) > (far ? 1e-5f : near);
        part = 0.0f, cell = float2(0.0f), cells = 0.0f;
        if (!between) return;
        part = far ? -here * (1.0f / there) : here * (1.0f / (here - there));
        const float3 on = far ? at + part * stands : lerp(at, stands, part);
        const float4 across = asfloat(C[CASTER_ACROSS / 4]), down = asfloat(C[CASTER_DOWN / 4]), over = asfloat(C[CASTER_OVER / 4]);
        const float w = dot(over.xyz, on) + over.w;
        between = w > 0.0f;
        if (!between) return;
        const float by = 1.0f / w;
        cell = float2(dot(across.xyz, on) + across.w, dot(down.xyz, on) + down.w) * by;
        cells = sqrt(length(across.xyz - cell.x * over.xyz) * length(down.xyz - cell.y * over.xyz)) * by;
    }
};
// How much of a disc of a lamp a caster lets by. `radius`: of that disc; `wide`: how large the pixel is that asks.
float letsBy(uint4* C, float3 at, float3 stands, bool far, float radius, float wide) {
    const Crossing x = Crossing(C, at, stands, far);
    if (!x.between) return 1.0f;
    const float3 way = far ? stands : stands - at;
    const float slant = max(abs(dot(asfloat(C[CASTER_PLANE / 4]).xyz, way)) * (1.0f / sqrt(dot(way, way))), 0.05f);
    const float disc = (2.0f * radius * x.part + wide * (far ? 1.0f : 1.0f - x.part)) * x.cells * (1.0f / sqrt(slant));
    const uint4 s = C[CASTER_SIZE / 4];
    const float2 last = float2(float(C[CASTER_LAST / 4].x & 0xFFFFu), float(C[CASTER_LAST / 4].x >> 16));
    const float reach = disc + 2.0f;
    if (any(x.cell < -reach) || any(x.cell > last + reach)) return 1.0f;
    return 1.0f - asfloat(s.w) * coverAt((uint*)g.products[s.y], uint2(s.x & 0xFFFFu, s.x >> 16), x.cell, disc);
}
// A plane that goes through the lamp's disc, or past it so near that a part of it may lie on either side.
bool cuts(uint4* C, float3 stands, float radius) {
    const float4 plane = asfloat(C[CASTER_PLANE / 4]);
    const float off = abs(dot(plane.xyz, stands) + plane.w);
    return off < radius && off > 1e-4f * (1.0f + abs(plane.w));
}
// How much of a lamp is seen from a place: the mean over it of what all together let by.
float shareOf(uint lamp, float3 at, float wide) {
    uint4* L = g.table + 1u + (LAMP_WORDS / 4u) * lamp;
    const float3 stands = asfloat(L[0].xyz);
    const bool far = L[0].w != 0u;
    const float radius = asfloat(L[LAMP_RADIUS / 4].x);
    float all = 1.0f;
    uint some = 0u;
    for (uint k = 0u; k < g.casters && all > 0.0f; ++k) {
        uint4* C = casterOf(k);
        if ((C[CASTER_LAMPS / 4].z >> lamp & 1u) == 0u) continue;
        const float by = letsBy(C, at, stands, far, radius, wide);
        all *= by;
        if (by < 0.998f) ++some;
        if (!far && cuts(C, stands, radius)) some += 2u;
    }
    if (some < 2u || !(all > 0.0f) || !(radius > 0.0f)) return all;
    // In pieces, each a disc of its share of the area.
    const float3 way = far ? stands : stands - at, z = way * (1.0f / sqrt(dot(way, way)));
    const float3 x = normalize(abs(z.x) < 0.6f ? cross(z, float3(1.0f, 0.0f, 0.0f)) : cross(z, float3(0.0f, 1.0f, 0.0f))), y = cross(z, x);
    float sum = 0.0f;
    for (uint i = 0u; i < kPieces; ++i) {
        const float r = radius * sqrt((float(i) + 0.5f) * (1.0f / float(kPieces))), a = 2.3999632f * float(i);
        const float3 piece = stands + (r * cos(a)) * x + (r * sin(a)) * y;
        float by = 1.0f;
        for (uint k = 0u; k < g.casters && by > 0.0f; ++k) {
            uint4* C = casterOf(k);
            if ((C[CASTER_LAMPS / 4].z >> lamp & 1u) != 0u) by *= letsBy(C, at, piece, far, radius * (1.0f / sqrt(float(kPieces))), wide);
        }
        sum += by;
    }
    return sum * (1.0f / float(kPieces));
}

float3 arrives(uint4* R, float3 at, float wide) {
    const uint4 normal = R[RUN_NORMAL / 4];
    const float3 n = asfloat(normal.xyz);
    float3 sum = asfloat(g.table[0].xyz);
    for (uint mask = R[RUN_LAMPS / 4].x; mask != 0u; mask &= mask - 1u) {
        const uint lamp = firstbitlow(mask);
        uint4* L = g.table + 1u + (LAMP_WORDS / 4u) * lamp;
        const uint4 stands = L[0];
        const float4 gives = asfloat(L[1]);
        const float3 way = stands.w != 0u ? asfloat(stands.xyz) : asfloat(stands.xyz) - at;
        const float d2 = dot(way, way), c = dot(n, way) * (1.0f / sqrt(max(d2, 1e-12f)));
        const float face = normal.w != 0u ? 0.5f + 0.5f * c : max(c, 0.0f);
        if (!(face > 0.0f)) continue;
        sum += gives.xyz * (shareOf(lamp, at, wide) * face * (1.0f / (1.0f + (stands.w != 0u ? 0.0f : d2 * gives.w))));
    }
    return sum;
}
// How far apart two pixels' places are there.
float apart(uint4* R, float2 q, float3 at) {
    const float3 x = placeOf(R, q + float2(1.0f, 0.0f)) - at, y = placeOf(R, q + float2(0.0f, 1.0f)) - at;
    return sqrt(sqrt(dot(x, x) * dot(y, y)));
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
    ((uint2*)(g.light + in.y))[own] = packed3(arrives(R, placeOf(R, q), apart(R, q, placeOf(R, q))));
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
    // Or the edge of a shadow lies in it that is narrower than two tiles: something and nothing, or two shades, of a caster's cover before it.
    const float side = sqrt(side2);
    for (uint mask = asks ? 0u : R[RUN_LAMPS / 4].x; mask != 0u && !asks; mask &= mask - 1u) {
        const uint lamp = firstbitlow(mask);
        uint4* L = g.table + 1u + (LAMP_WORDS / 4u) * lamp;
        const float3 stands = asfloat(L[0].xyz);
        const bool far = L[0].w != 0u;
        const float radius = asfloat(L[LAMP_RADIUS / 4].x);
        for (uint k = 0u; k < g.casters && !asks; ++k) {
            uint4* C = casterOf(k);
            if ((C[CASTER_LAMPS / 4].z >> lamp & 1u) == 0u) continue;
            float2 low = float2(1e30f), high = float2(-1e30f);
            uint many = 0u;
            float most = 0.0f, cells = 0.0f;
            for (uint c = 0u; c < 4u; ++c) {
                const Crossing x = Crossing(C, placeOf(R, tileFrom(run, own) + 8.0f * float2(float(c & 1u), float(c >> 1))), stands, far);
                if (!x.between) continue;
                ++many, low = min(low, x.cell), high = max(high, x.cell);
                cells = max(cells, x.cells), most = max(most, x.part);
            }
            if (many == 0u) continue;
            const float edge = 2.0f * radius * most, reach = edge * cells + 2.0f;
            // How wide it is where it falls: by how much farther that is than the caster is from the lamp.
            if (many == 4u && edge > 2.0f * side * (far ? 1.0f : 1.0f - most)) continue;
            low -= reach, high += reach;
            const float2 last = float2(float(C[CASTER_LAST / 4].x & 0xFFFFu), float(C[CASTER_LAST / 4].x >> 16));
            if (any(high < float2(0.0f)) || any(low > last)) continue;
            const uint4 s = C[CASTER_SIZE / 4];
            const float2 ends = coverBetween((uint*)g.products[s.y], uint2(s.x & 0xFFFFu, s.x >> 16), low, high);
            asks = (many == 4u ? ends.y - ends.x : ends.y) * asfloat(s.w) > 1.0f / 64.0f;
        }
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
    ((uint2*)(g.light + g.firstCell))[k * side * side + lane] = packed3(arrives(R, placeOf(R, q), wide * apart(R, q, placeOf(R, q))));
}
