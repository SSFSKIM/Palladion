// How far a view's see-through surfaces part while the shutter is open, tile by tile, and the fragments of the tiles where they do: engine.shutter.glass,
// between the lists and their layer. The layer has one motion for a pixel, its nearest surface's; what lies behind that and goes elsewhere is looked up in
// these (../regions/kept_sheets.slang).
//
//   csApart   each tile's distinct motions, of all its fragments; and whether two are farther apart than an eye would miss
//   csKeep    of those tiles the fragments
import palladion.gpu.push;
import palladion.gpu.bump;
#include "half16.slang"
#include "draw_code.slang"
#include "moves.slang"
#include "distinct.slang"
#include "fragments.slang"
#include "kept_sheets.slang"
#include "palladion/tile_list.slang"

struct ApartPush {
    DrawMotion* draws;
    uint* shown;                // a bit for each draw: its colour is shown as it is
    uint* heads;                // the view's lists, as the raster left them
    uint* nodes;
    [MayBeNull] uint* ways;     // through_ways.slang's; null: no see-through surface changes its shape
    List* own;                  // [tile]
    uint* kept;                 // kept_sheets.slang's
    [MayBeNullIn("csApart")] BumpCounter* pool;  // of `kept`, behind the tiles
    uint* tiles;                // those that are kept, tile_list.slang's of one class
    uint2 size;
    float scale;                // of a draw's motion
    float tolerance;            // px between motions that count as one
    float limit;                // and between two that part
    float range;                // draw_code.slang's
};
[[vk::push_constant]] ConstantBuffer<ApartPush> g;
static const uint kApart = 1u << 29u;  // in List::n: the tile is kept
static const uint kLongest = 128u;     // links of one pixel that are walked
uint tileCount() { return ((g.size.x + 15u) / 16u) * ((g.size.y + 15u) / 16u); }

struct Walk {
    uint cell, count, at, link;
    uint words;   // where the fragment's are among the nodes
    uint way;     // its own, where its draw has none
    __init(uint2 xy) {
        cell = cellOf(xy, g.size.x), at = 0u, words = 0u, way = 0u;
        count = min(g.heads[cellCount(g.size) + cell], kLongest);
        link = count > kNear ? g.heads[cell] : 0u;
    }
    [mutating] bool next() {
        if (at >= count) return false;
        const uint k = at++;
        if (k < kNear) {
            const uint place = placeAt(cell, k);
            words = place;
            if (g.ways != nullptr) way = g.ways[place / 4u];
            return true;
        }
        if (link == 0u) return false;  // refused by the pool: the frame is drawn again
        const uint node = placeWords(g.size) + 8u * (link - 1u);
        link = g.nodes[node], way = g.nodes[node + 1u], words = node + 4u;
        return true;
    }
    float2 motion(uint2 xy) {
        const DrawMotion d = g.draws[g.nodes[words] >> 16u];
        if (changes(d)) return g.ways != nullptr && way != 0u ? unpacked(way) : resting(float2(0));
        return resting(motionOf(d, int2(xy), asfloat(g.nodes[words + 1u]), g.scale));
    }
};

// In one cell of a grid, so that who is alike doesn't go by who came first. What stands still is alike to nothing else.
bool alike(uint a, float2 v) {
    const float2 w = unpacked(a);
    return all(w == 0.0) == all(v == 0.0) && all(floor(w / (0.125 * g.tolerance)) == floor(v / (0.125 * g.tolerance)));
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csApart(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    static const uint kMine = 6u;  // motions of one pixel
    const uint2 xy = gid.xy * 16u + lid.xy;
    const uint tile = gid.y * ((g.size.x + 15u) / 16u) + gid.x;
    if (i == 0u) sharedFlags = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint mine[kMine];
    uint n = 0u;
    if (all(xy < g.size)) {
        Walk walk = Walk(xy);
        while (walk.next()) {
            // Of motions that are as good as one the largest code, and of too many those with the largest: in whatever order the raster left them.
            const float2 v = walk.motion(xy);
            const uint code = packed(v);
            uint to = 0u, least = 0u;
            for (; to < n && !alike(mine[to], v); ++to)
                if (mine[to] < mine[least]) least = to;
            if (to < n) mine[to] = max(mine[to], code);
            else if (n < kMine) mine[n++] = code;
            else if (code > mine[least]) mine[least] = code;
        }
        if (n != 0u) InterlockedOr(sharedFlags, 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    const bool some = sharedFlags != 0u;
    // distinct.slang's rule, of several a thread.
    uint taken[kMost], have = 0u;
    float longest = 0.0;
    for (; some && have < kMost; ++have) {
        float value = -1.0;
        uint code = 0u;
        for (uint j = 0; j < n; ++j) {
            const float2 v = unpacked(mine[j]);
            float is = have == 0u ? length(v) : 1e30;
            for (uint k = 0; k < have; ++k) is = min(is, between(v, unpacked(taken[k])));
            if (is > value || (is == value && mine[j] > code)) value = is, code = mine[j];
        }
        GroupMemoryBarrierWithGroupSync();
        if (i == 0u) sharedBest = 0u, sharedTie = 0u;
        GroupMemoryBarrierWithGroupSync();
        if (value >= 0.0) InterlockedMax(sharedBest, asuint(value));
        GroupMemoryBarrierWithGroupSync();
        if (value >= 0.0 && asuint(value) == sharedBest) InterlockedMax(sharedTie, code);
        GroupMemoryBarrierWithGroupSync();
        const float best = asfloat(sharedBest);
        if (have == 0u) longest = best;
        else if (best <= g.tolerance) break;
        taken[have] = sharedTie;
    }
    if (i != 0u) return;
    if (tile == 0u) openTileList(g.tiles, 0u, 1u, tileCount());
    const bool parts = together(taken, have, g.limit) != 0u;
    List* to = g.own + tile;
    to->n = have | (parts ? kApart : 0u);
    to->longest = longest;
    for (uint k = 0; k < have; ++k) to->v[k] = taken[k];
    g.kept[tile] = 0u;
    if (parts) fileTile(g.tiles, 0u, 1u, tileCount(), gid.xy);
}

bool goesBefore(uint a, uint b) {
    const uint4 x = *(uint4*)(g.nodes + a), y = *(uint4*)(g.nodes + b);
    return x.x != y.x ? x.x > y.x : x.z != y.z ? x.z > y.z : x.w > y.w;
}
groupshared uint sheetsBefore;
[shader("compute")]
[numthreads(16, 16, 1)]
void csKeep(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    if (gid.x >= tileCount()) return;
    const uint2 at = tileOf(g.tiles, 0u, gid.x), xy = at * 16u + lid.xy;
    const uint tile = at.y * ((g.size.x + 15u) / 16u) + at.x;
    if (i == 0u) sheetsBefore = 0u;
    GroupMemoryBarrierWithGroupSync();
    // The nearest first, and of equally near ones by what they are: the lists' order is the raster's. More than are kept in the end, as triangles that
    // share an edge have a part of a pixel each.
    static const uint kDeep = kMostSheets + 8u;
    float depth[kDeep];
    uint words[kDeep], way[kDeep];
    uint n = 0u;
    if (all(xy < g.size)) {
        Walk walk = Walk(xy);
        while (walk.next()) {
            const float z = asfloat(g.nodes[walk.words + 1u]);
            const uint here = walk.words, v = packed(walk.motion(xy));
            uint to = n;
            while (to > 0u && (z > depth[to - 1u] || (z == depth[to - 1u] && goesBefore(here, words[to - 1u])))) --to;
            if (to >= kDeep) continue;
            for (uint k = min(n, kDeep - 1u); k > to; --k) depth[k] = depth[k - 1u], words[k] = words[k - 1u], way[k] = way[k - 1u];
            depth[to] = z, words[to] = here, way[to] = v;
            n = min(n + 1u, kDeep);
        }
    }
    uint3 kept[kMostSheets];
    uint of[kMostSheets];  // the draw << 4 | the samples that it has
    uint m = 0u;
    for (uint k = 0; k < n; ++k) {
        const uint4 w = *(uint4*)(g.nodes + words[k]);
        const uint draw = w.x >> 16u, mask = w.x & 15u;
        const bool card = (w.x & kCard) != 0u;
        const float alpha = card ? h2f(w.z >> 16u) : opacityOf(w.x);
        if (alpha <= 0.0 || mask == 0u) continue;
        float3 light = card ? unpackCardLight(w.x, w.w) : unpackLight(w.w);
        const bool shown = (g.shown[draw >> 5u] >> (draw & 31u) & 1u) != 0u || (!card && isShown(w.w));
        float cover = alpha * 0.25 * float(countbits(mask));
        // A neighbour of it over the rest of the pixel: one surface.
        uint with = m;
        for (uint j = m; j-- > 0u && with == m;)
            if (of[j] >> 4u == draw && (of[j] & mask) == 0u && isShown(kept[j].z) == shown && distance(unpacked(kept[j].x), unpacked(way[k])) < g.tolerance) with = j;
        if (with < m) {
            const float had = h2f(kept[with].y >> 16u);
            light = (had * unpackLight(kept[with].z) + cover * light) / (had + cover);
            kept[with].y = (kept[with].y & 0xffffu) | f2h(had + cover) << 16u;
            kept[with].z = shown ? packShown(light) : packLight(light);
            of[with] |= mask;
            continue;
        }
        if (m == kMostSheets) break;
        kept[m] = uint3(way[k], f2h(keptDepth(depth[k], g.range)) | f2h(cover) << 16u, shown ? packShown(light) : packLight(light));
        of[m++] = draw << 4u | mask;
    }
    uint first;
    InterlockedAdd(sheetsBefore, m, first);
    GroupMemoryBarrierWithGroupSync();
    const uint all_ = sheetsBefore;
    GroupMemoryBarrierWithGroupSync();
    if (i == 0u) {
        const uint base = bumpTake(g.pool, kSheetHeads + kSheetWords * all_);
        sheetsBefore = bumpRefused(base) ? 0u : base + 1u;
    }
    GroupMemoryBarrierWithGroupSync();
    if (sheetsBefore == 0u) return;  // the frame is drawn again
    uint* to = g.kept + (tileCount() + sheetsBefore - 1u);
    to[i] = first << 5u | m;
    for (uint k = 0; k < m; ++k) {
        uint* sheet = to + kSheetHeads + kSheetWords * (first + k);
        sheet[0] = kept[k].x, sheet[1] = kept[k].y, sheet[2] = kept[k].z;
    }
    if (i == 0u) g.kept[tile] = sheetsBefore;
}
