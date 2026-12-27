// The row, the placement and the values of a tile's material. One place per tile,
// numbered as the crowd has them. See materials.cpp for the recording's table.
import palladion.graph.material_points;
#include "scene_types.slang"
#include "triangles.slang"
#include "crowd_tiles.h.slang"
#include "tile_draws.slang"
#include "copy_values.slang"
#include "palladion/light_colour.slang"
#include "surface_image.slang"
#include "copy_finish.slang"
#include "row_stands.h.slang"

struct Push {
    Shaded* shaded;
    CrowdTiles* tiles;
    TileDraw* draws;
    uint* tables;
    MaterialLook* worn;
    uint* needed;
    uint drawAt, wears, first, values, stride, room;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float3 turned(float t[9], float3 v) {
    return float3(t[0], t[1], t[2]) * v.x + float3(t[3], t[4], t[5]) * v.y + float3(t[6], t[7], t[8]) * v.z;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csTileCopies(uint3 id : SV_DispatchThreadID) {
    const uint i = id.x + 64u * 32768u * id.y;
    if (g.tiles->tiles > g.room) {
        if (i == 0u) g.needed[0] = g.tiles->tiles;
        return;
    }
    if (i >= g.tiles->tiles) return;
    const CrowdTile tile = crowdTiles(g.tiles)[i];
    const uint look = g.tables[g.drawAt + tile.draw] - 1u;
    const TileDraw d = g.draws[look];
    const uint a = (d.steps - 1u) / 2u, b = d.steps / 2u;
    Stands s = standsAt(d.matrices + d.stride * a, tile.row);
    if (b != a) s = between(s, standsAt(d.matrices + d.stride * b, tile.row), .5);
    float3 axis[3];
    Place p = {};
    [ForceUnroll] for (uint j = 0; j < 3; ++j) {
        const float3 v = float3(d.below[3*j], d.below[3*j+1], d.below[3*j+2]);
        axis[j] = turned(d.over, s.x * v.x + s.y * v.y + s.z * v.z);
        [ForceUnroll] for (uint k = 0; k < 3; ++k) p.turn[3*j+k] = axis[j][k];
    }
    // Keep the origin in the same frame as the raster's, including below and the row's placement.
    const float3 corner = d.shape.place[0].xyz;
    const float3 at = tile.corner - (axis[0]*corner.x + axis[1]*corner.y + axis[2]*corner.z);
    [ForceUnroll] for (uint k = 0; k < 3; ++k) p.high[k] = g.shaded->step->originHigh[k], p.low[k] = g.shaded->step->originLow[k] + at[k];
    p.word = uint(dot(cross(axis[0], axis[1]), axis[2]) < 0.0);
    g.shaded->runs[0].places[i] = p;
    g.shaded->runs[0].looks[i] = finishOf(d.look, d.own, d.values, tile.row);
    const Chunk chunk = { tile.draw, i, 0u, 0u, 0u, 0u, 1u };
    g.shaded->copies[i] = chunk;

    MaterialLook o = g.worn[look];
    const Wear w = ((Wear*)(g.tables + g.wears))[look];
    // Only the two sides of a texel go back through this map. A card
    // with zero thickness still has a perfectly good inverse on its plane.
    const float3 n = cross(tile.across, tile.up);
    const float one = 1.0 / max(dot(n, n), 1e-30);
    const float3 across = cross(tile.up, n) * one, up = cross(n, tile.across) * one;
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        o.own[k].xyz = d.shape.place[1][k] * across + d.shape.place[2][k] * up;
        if (d.own[0] != 0xffffffffu) o.own[k].w = d.values[d.own[0] + 3u * tile.row + k];
    }
    if (w.count != 0u) {
        uint* words = (uint*)g.worn;
        uint* from = words + o.values;
        o.values = g.values + i * g.stride;
        uint* to = words + o.values;
        for (uint k = 0u; k < w.words; ++k) to[k] = from[k];
        Field* fields = (Field*)(g.tables + g.wears + 4u * w.first);
        uint4* params = (uint4*)((uint*)g.draws + d.params);  // abi::CopyParam, at the tile's step
        for (uint k = 0u; k < w.count; ++k) {
            const uint4 loc = params[k];
            float* source = loc.w != 0u ? d.numbers : d.values;
            to[fields[k].word] = bitsOf(fields[k], asuint(source[loc.x + loc.y * tile.row]));
        }
    }
    g.worn[g.first + i] = o;
}
