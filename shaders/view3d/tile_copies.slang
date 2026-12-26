// The row, the placement and the values of a tile's material. One place per tile,
// numbered as the crowd has them. See materials.cpp for the recording's table.
import palladion.graph.material_points;
#include "scene_types.slang"
#include "triangles.slang"
#include "crowd_tiles.h.slang"
#include "tile_draws.slang"
#include "copy_values.slang"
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
    g.shaded->runs[0].looks[i] = d.look;
    const Chunk chunk = { tile.draw, i, 0u, 0u, 0u, 0u, 1u };
    g.shaded->copies[i] = chunk;

    MaterialLook o = g.worn[look];
    const Wear w = ((Wear*)(g.tables + g.wears))[look];
    const float3 x = cross(axis[1], axis[2]), y = cross(axis[2], axis[0]), z = cross(axis[0], axis[1]);
    const float volume = dot(axis[0], x), one = volume != 0.0 && isfinite(1.0 / volume) ? 1.0 / volume : 0.0;
    o.own[0].xyz = x * one, o.own[1].xyz = y * one, o.own[2].xyz = z * one;
    if (d.color != 0xffffffffu) {
        [ForceUnroll] for (uint k = 0; k < 3; ++k) o.own[k].w = d.values[d.color + 3u * tile.row + k];
    }
    if (w.count != 0u) {
        uint* words = (uint*)g.worn;
        uint* from = words + o.values;
        o.values = g.values + i * g.stride;
        uint* to = words + o.values;
        for (uint k = 0u; k < w.words; ++k) to[k] = from[k];
        Field* fields = (Field*)(g.tables + g.wears + 4u * w.first);
        uint2* params = (uint2*)((uint*)g.draws + d.params);
        for (uint k = 0u; k < w.count; ++k) {
            const uint2 loc = params[k];
            to[fields[k].word] = bitsOf(fields[k], d.values[loc.x + loc.y * tile.row]);
        }
    }
    g.worn[g.first + i] = o;
}
