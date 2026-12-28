// Lays the overlay of a step that is cut (layer_view.h's LayerStack, whose `lay` this repeats): its kept layers, and
// between them what each of its runs shows, a tile a group, from the front. The group first looks at which cells' tiles
// each layer has under this one, sixteen layers at a time: one with nothing there is left out, and nothing is looked at
// behind one that is opaque all over, or a run that is. Then its lanes lay what is left, a pixel each.
#define PAINTS 1
#include "coverage2d_paint.slang"
#include "overlay_record.slang"
#include "../tier1/half16.slang"

struct Stack {
    uint* paints;        // the layers' rows, the front one last, then the base's, then their places; `under` last
    uint64_t* products;  // where they are: of each run, the lowest first, its overlay's pixels and tiles; then each layer
    uint4* pixels;       // the overlay's: a stored tile's 256 places are together (an opaque one's, by halves)
    uint4* records;      // the overlay's: one a tile
    uint width;
    uint height;
    uint begin;          // the first tile
    uint count;          // and how many
    uint columns;        // groups in a row of the dispatch
    uint layers;
    uint runs;
    uint base;           // 1 + the row that the first of them lies on; 0: on nothing
    uint under;          // the word of `paints` from which on it says by run how many of the layers lie under it
};
[[vk::push_constant]] ConstantBuffer<Stack> g;

static const uint kLanes = 256u;

// By layer of this round, SIDE x SIDE of its tiles from sFrom on: where what the tile's word names is, whose low four
// bits are the word's; 0: nothing shows.
groupshared uint2 sTiles[kLanes];
groupshared int2 sFrom[16];
groupshared uint sLive, sOpen;  // layers that show, and that let something through, a bit each

uint4* placeOf(Row row) { return (uint4*)(g.paints + row.at()); }
Row rowOf(uint k) {
    uint4* at = (uint4*)g.paints + PAINT_WORDS / 4 * k;
    return Row(at[0], at[1]);
}
int2 cellTile(float2 p) { return int2(floor(p)) >> 4; }  // LAYER_TILE is 16

uint2 look(uint4* place, int2 at) {
    if (any(at < 0)) return uint2(0u);
    const uint2 tile = uint2(at), of = tile / uint(LAYER_PART), grid = place[LAYER_ACROSS / 4].xy;
    if (any(of >= grid)) return uint2(0u);
    uint4* part = place + LAYER_PLACE_WORDS / 4 + LAYER_PART_WORDS / 4 * (of.y * grid.x + of.x);
    const uint4 where = part[0];
    const uint2 own = tile - where.xy;
    if (any(own >= where.zw)) return uint2(0u);
    uint* words = (uint*)g.products[2u * g.runs + part[1].x];
    const uint word = words[own.y * where.z + own.x];
    if ((word & 7u) == LAYER_EMPTY) return uint2(0u);
    const uint64_t to = uint64_t(words + (word >> 4));
    return uint2(uint(to) | (word & 15u), uint(to >> 32));
}
float4 halves(uint2 v) { return float4(unpackHalf2(v.x), unpackHalf2(v.y)); }

// SIDE: how many of a layer's tiles lie under one of the frame along an axis at most: a pixel is up to 2.83 cells, the
// sixteen's middles 43 apart, and 60 along an axis that lies askew. RUNS: the step has any.
void stackTile<let SIDE : uint, let TURNS : bool, let RUNS : bool>(uint3 group, uint lane) {
    static const uint each = SIDE * SIDE, most = min(kLanes / each, 16u);
    const uint slot = group.y * g.columns + group.x;
    if (slot >= g.count) return;
    const uint tile = g.begin + slot, across = (g.width + 15u) / 16u, first = 256u * tile;
    const uint2 corner = 16u * uint2(tile % across, tile / across), last = min(corner + 15u, uint2(g.width, g.height) - 1u);
    const uint2 own_ = corner + uint2(lane & 15u, lane >> 4), pixel = min(own_, last);  // past the frame's edge the last

    float3 color = float3(0.0f);
    float left = 1.0f, open = 1.0f;  // of what is below all so far; of the layers alone
    float4 points = float4(1.0f);    // what the runs let through there
    bool stored = false, opaque = false;  // of the tile: its pixels may differ; nothing below shows
    uint run = RUNS ? g.runs : 0u;
    for (uint end = g.layers;;) {
        if (RUNS && run != 0u && end == g.paints[g.under + run - 1u]) {
            --run;
            uint4* drawn = (uint4*)g.products[2u * run];
            const uint4 was = ((uint4*)g.products[2u * run + 1u])[tile];
            // A value of all the tile, or where its pixels are.
            const bool pixels = was.x >= OVERLAY_OPAQUE, whole = pixels ? was.x == OVERLAY_OPAQUE : (was.y >> 16) == 0x3C00u && all(was.zw == OVERLAY_WHOLE);
            stored = stored || pixels;
            if (open > 0.0f) {
                const uint4 y5 = !pixels ? was : whole ? uint4(((uint2*)(drawn + was.y))[lane], OVERLAY_WHOLE, OVERLAY_WHOLE) : drawn[was.y + lane];
                const float4 c = halves(y5.xy);
                color += left * c.xyz;
                left *= 1.0f - c.w;
                points *= 1.0f - halves(y5.zw);
                if (left == 0.0f && all(points == 0.0f)) open = 0.0f;
            }
            if (whole) {
                opaque = true;
                break;
            }
        }
        if (end == 0u) break;
        if (lane == 0u) sLive = 0u, sOpen = 0u;
        GroupMemoryBarrierWithGroupSync();
        const uint k = lane / each, here = min(RUNS && run != 0u ? end - g.paints[g.under + run - 1u] : end, most);
        if (k < here) {
            const Row row = rowOf(end - 1u - k);
            uint4* place = placeOf(row);
            const float2 a = layerPoint(place, corner), b = layerPoint(place, uint2(last.x, corner.y)), c = layerPoint(place, uint2(corner.x, last.y)),
                         d = layerPoint(place, last);
            const int2 from = cellTile(min(min(a, b), min(c, d))), to = cellTile(max(max(a, b), max(c, d)));
            const uint n = lane % each;
            if (n == 0u) sFrom[k] = from;
            const int2 at = from + int2(int(n % SIDE), int(n / SIDE));
            uint2 found = uint2(0u);
            if (all(at <= to)) {
                found = look(place, at);
                if (any(found != 0u)) InterlockedOr(sLive, 1u << k);
                if ((found.x & LAYER_OPAQUE) == 0u || asfloat(row.color.w) != 1.0f) InterlockedOr(sOpen, 1u << k);
            }
            sTiles[lane] = found;
        }
        GroupMemoryBarrierWithGroupSync();
        const uint closed = ~sOpen & ((1u << here) - 1u);
        uint live = sLive;
        if (closed != 0u) live &= (2u << firstbitlow(closed)) - 1u;
        stored = stored || live != 0u;
        for (; live != 0u && open > 0.0f; live &= live - 1u) {
            const uint of = firstbitlow(live);
            const Row row = rowOf(end - 1u - of);
            uint4* place = placeOf(row);
            const float2 p = layerPoint(place, pixel);
            const int2 at = cellTile(p), own = at - sFrom[of];
            const uint2 found = sTiles[each * of + SIDE * uint(own.y) + uint(own.x)];
            if (all(found == 0u)) continue;
            uint* w = (uint*)(uint64_t(found.x & ~15u) | (uint64_t(found.y) << 32));
            const float4 v = layerPainted(row, layerIn<TURNS>(place, found.x & 15u, w, p - float2(LAYER_TILE * at)));
            color += left * v.xyz;
            left *= 1.0f - v.w;
            open *= 1.0f - v.w;
        }
        if (closed != 0u) {
            opaque = true;
            break;
        }
        end -= here;
        GroupMemoryBarrierWithGroupSync();  // the next round's words are over these
    }
    if (!opaque && g.base != 0u) {
        if (open > 0.0f) color += left * (float3(rowOf(g.base - 1u).color.xyz) * asfloat(0x33800000u)), left = open = 0.0f;
        opaque = true;
    }
    const uint4 y5 = packUnits(float4(clamp(color, float3(0.0f), float3(1.0f)), 1.0f - left), points * open);
    if (lane == 0u) g.records[tile] = stored ? uint4(opaque ? OVERLAY_OPAQUE : OVERLAY_STORED, first, 0u, 0u) : y5;
    if (!stored || any(own_ != pixel)) return;
    if (opaque) ((uint2*)(g.pixels + first))[lane] = y5.xy;
    else g.pixels[first + lane] = y5;
}

#define STACK(NAME, SIDE, TURNS, RUNS)              \
    [shader("compute")] [numthreads(256, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { stackTile<SIDE, TURNS, RUNS>(group, lane); }

STACK(stack, 4u, false, false)
STACK(stackTurned, 5u, true, false)
STACK(stackRuns, 4u, false, true)
STACK(stackRunsTurned, 5u, true, true)
