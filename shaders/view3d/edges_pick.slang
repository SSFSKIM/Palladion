// Which pixels of a view may have to be cleaned: those whose samples show colours that a viewer tells apart, and those round
// them, where the same edge may pass by all samples. It's the samples that are compared and not the pixels, so that an edge
// that moves on is the same edge wherever in a pixel it stands.
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
uint shownLook() { return g.frame->look; }
float ocioTableAt(uint i) { return ((float*)(g.frame + 1))[g.frame->tables + i]; }
#include "finished.slang"
#include "edges.slang"

// A pixel whose samples differ at all has a record of them.
groupshared uint groupApart[2];
[shader("compute")]
[numthreads(8, 8, 1)]
void csApart(uint3 t : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane < 2u) groupApart[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    const int2 p = int2(t.xy);
    const uint edge = has(p) ? g.edge.Load(int3(p, 0)) : 0u;
    if (edge != 0u) {
        uint4 w[4];
        float4 ow[2] = {float4(1e9), float4(0.0)}, light[2] = {float4(1e9), float4(0.0)};
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            w[s] = recordWords(edge, s);
            const Parts p4 = partsOfWords(w[s]);
            ow[0] = min(ow[0], p4.ow), ow[1] = max(ow[1], p4.ow), light[0] = min(light[0], p4.s), light[1] = max(light[1], p4.s);
        }
        // Two triangles of one surface mostly show nearly the same light, and that shows without the look: a colour that
        // changes by a share of itself changes by about half of that here.
        const float share = g.frame->apart / 200.0;
        if (!(all(ow[1] - ow[0] <= share * ow[1]) && all(light[1] - light[0] <= share * light[1]))) {
            float3 lo = 1e9, hi = -1e9;
            for (uint s = 0; s < 4; ++s) {
                uint4 its = w[0];
                [ForceUnroll] for (uint j = 1; j < 4; ++j) if (j == s) its = w[j];
                const float3 lab = shownLab(partsOfWords(its));
                lo = min(lo, lab), hi = max(hi, lab);
            }
            if (distance(lo, hi) > g.frame->apart) InterlockedOr(groupApart[lane >> 5u], 1u << (lane & 31u));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 tiles = tilesOf();
    if (lane == 0u && all(gid.xy < tiles)) g.tiles[gid.y * tiles.x + gid.x] = uint2(groupApart[0], groupApart[1]);
}

// The tiles with such pixels in them or beside them: a thread each.
uint2 up(uint2 m) { return uint2(m.x >> 8u | m.y << 24u, m.y >> 8u); }
uint2 down(uint2 m) { return uint2(m.x << 8u, m.y << 8u | m.x >> 24u); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csOpen(uint3 t : SV_DispatchThreadID) {
    const int2 tiles = int2(tilesOf());
    if (t.x >= uint(tiles.x * tiles.y)) return;
    const int2 tile = int2(t.x % uint(tiles.x), t.x / uint(tiles.x));
    // Three columns of tiles by three rows: first each row of tiles joined with the pixels above and below, then across.
    uint2 column[3];
    [ForceUnroll] for (int x = 0; x < 3; ++x) {
        uint2 m[3];
        [ForceUnroll] for (int y = 0; y < 3; ++y) {
            const int2 q = tile + int2(x, y) - 1;
            m[y] = all(q >= 0) && all(q < tiles) ? g.tiles[q.x + q.y * tiles.x] : 0u;
        }
        column[x] = m[1] | up(m[1]) | down(m[1]) | uint2(m[0].y >> 24u, 0u) | uint2(0u, m[2].x << 24u);
    }
    const uint2 most = ~0x80808080u, least = ~0x01010101u;  // all but the last pixel of each row, and all but the first
    const uint2 open = column[1] | (column[1] & most) << 1u | (column[1] & least) >> 1u | (column[0] & ~most) >> 7u | (column[2] & ~least) << 7u;
    if (any(open != 0u)) openTiles()[listed(g.open, 1u, 1u)] = {t.x, 0u, open};
}
