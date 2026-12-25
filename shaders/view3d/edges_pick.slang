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

static const float kEdgeSoft = 3.0;  // px of disc
// A pixel whose samples differ at all has a record of them.
groupshared uint groupApart[2];
[shader("compute")]
[numthreads(8, 8, 1)]
void csApart(uint3 t : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane < 2u) groupApart[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    const int2 p = int2(t.xy);
    const uint edge = has(p) ? g.edge.Load(int3(p, 0)) : 0u;
    // Of what is far out of focus a lens takes the mean of many pixels, and their edges with it.
    float disc = 0.0;
    if (edge != 0u && g.frame->disc.x != 0.0) {
        disc = 1e9;
        [ForceUnroll] for (int s = 0; s < 4; ++s) disc = min(disc, abs(g.frame->disc.x * loadMS(g.depth, p, s) + g.frame->disc.y));
    }
    if (edge != 0u && disc < kEdgeSoft) {
        uint4 before = 0u;
        float3 lo = 1e9, hi = -1e9;
        float faint = 1e9, bright = 0.0;
        for (uint s = 0; s < 4; ++s) {
            const uint4 w = recordWords(edge, s);
            if (s != 0u && all(w == before)) continue;
            before = w;
            const Parts v = partsOfWords(w);
            const float3 lab = shownLab(v);
            faint = min(faint, luminanceOf(v.s.rgb)), bright = max(bright, luminanceOf(v.s.rgb));
            lo = min(lo, lab), hi = max(hi, lab);
        }
        // Two lights that both show white are apart too, for a lens spreads them.
        if (distance(lo, hi) > g.frame->apart || bright > 1.5 * max(faint, 1.0)) InterlockedOr(groupApart[lane >> 5u], 1u << (lane & 31u));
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
