// Lays the overlay of a step that is cut (layer_view.h's LayerStack, whose `lay` this repeats): its kept layers, and
// between them what each of its runs shows, a tile a group, from the front. The group first looks at which cells' tiles
// each layer has under this one, sixteen layers at a time: one with nothing there is left out, and nothing is looked at
// behind one that is opaque all over, or a run that is. Then its lanes lay what is left, a pixel each. What a group that
// is laid lets through is known as it is entered, and one that shows nothing under the tile is passed over.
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
    uint pieces;         // the word of `paints` from which on the pieces between the layers are, four words each: how many of
                         // the layers lie under it; its kind, whether a mask's light counts << 2, a group's first piece << 8;
                         // a run's place, or the clip's and the mask's << 16, or a shade's over black and over white << 16,
                         // one more each, or 0; the group's fade
    uint count_of;       // and how many
};
[[vk::push_constant]] ConstantBuffer<Stack> g;

static const uint kLanes = 256u, kDeep = 2u;  // layer_view.h's kMostLaid
static const float3 kLight = float3(13933.0f, 46871.0f, 4732.0f) / 65536.0f;  // coverage2d_levels.slang's luminanceOf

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
uint4 pieceOf(uint k) { return ((uint4*)(g.paints + g.pieces))[k]; }

// What a run shows under the lane's pixel, and of the tile: whether its pixels may differ, and nothing shows below them.
struct Shown {
    uint4 y5;
    bool pixels, whole;
    __init(uint run, uint tile, uint lane) {
        uint4* drawn = (uint4*)g.products[2u * run];
        const uint4 was = ((uint4*)g.products[2u * run + 1u])[tile];
        // A value of all the tile, or where its pixels are.
        pixels = was.x >= OVERLAY_OPAQUE;
        whole = pixels ? was.x == OVERLAY_OPAQUE : (was.y >> 16) == 0x3C00u && all(was.zw == OVERLAY_WHOLE);
        y5 = !pixels ? was : whole ? uint4(((uint2*)(drawn + was.y))[lane], OVERLAY_WHOLE, OVERLAY_WHOLE) : drawn[was.y + lane];
    }
};
// The layers' own light, laid so far from the front, and what a group lets through.
struct Level {
    float3 color, left;  // `left`: of what is below all so far, by channel, which differ under shades alone
    float open;        // of the layers alone
    float4 points;     // what the runs let through there
    float seen;        // of a group: how much of it shows, and there
    float4 let_;
    __init(float seen_, float4 there) {
        color = float3(0.0f), left = float3(1.0f), open = 1.0f, points = float4(1.0f), seen = seen_, let_ = there;
    }
    [mutating] void close() { if (all(left == 0.0f) && all(points == 0.0f)) open = 0.0f; }
};

// SIDE: how many of a layer's tiles lie under one of the frame along an axis at most: a pixel is up to 2.83 cells, the
// sixteen's middles 43 apart, and 60 along an axis that lies askew. RUNS: the step has any. GROUPS: it has groups that are laid.
// SHADES: runs or layers that take a factor by channel of what is below.
void stackTile<let SIDE : uint, let TURNS : bool, let RUNS : bool, let GROUPS : bool, let SHADES : bool>(uint3 group, uint lane) {
    static const uint each = SIDE * SIDE, most = min(kLanes / each, 16u);
    const uint slot = group.y * g.columns + group.x;
    if (slot >= g.count) return;
    const uint tile = g.begin + slot, across = (g.width + 15u) / 16u, first = 256u * tile;
    const uint2 corner = 16u * uint2(tile % across, tile / across), last = min(corner + 15u, uint2(g.width, g.height) - 1u);
    const uint2 own_ = corner + uint2(lane & 15u, lane >> 4), pixel = min(own_, last);  // past the frame's edge the last

    Level l = Level(1.0f, float4(1.0f)), over[kDeep];
    bool solid[kDeep];                    // of a group: all of it shows, all over the tile
    bool covered = false;                 // of the group: nothing below what is laid of it shows in it
    uint starts[kDeep], depth = 0u;       // the pieces that the groups start with
    bool stored = false, opaque = false;  // of the tile: its pixels may differ; nothing below shows
    uint next = RUNS ? g.count_of : 0u;
    for (uint end = g.layers;;) {
        while (RUNS && next != 0u) {
            const uint4 piece = pieceOf(next - 1u);
            if (piece.x != end) break;
            --next;
            if (SHADES && (piece.y & 3u) == 3u) {
                float3 black = float3(0.0f), white = float3(1.0f);
                if ((piece.z & 0xFFFFu) != 0u) {
                    const Shown run = Shown((piece.z & 0xFFFFu) - 1u, tile, lane);
                    stored = stored || run.pixels, black = halves(run.y5.xy).xyz;
                }
                if ((piece.z >> 16) != 0u) {
                    const Shown run = Shown((piece.z >> 16) - 1u, tile, lane);
                    stored = stored || run.pixels, white = halves(run.y5.xy).xyz;
                }
                if (l.open > 0.0f) {
                    l.color += l.left * black;
                    l.left *= white - black;
                }
                continue;
            }
            if (!GROUPS || (piece.y & 3u) == 0u) {
                const Shown run = Shown(piece.z, tile, lane);
                stored = stored || run.pixels;
                if (l.open > 0.0f) {
                    const float4 c = halves(run.y5.xy);
                    l.color += l.left * c.xyz;
                    l.left *= 1.0f - c.w;
                    l.points *= 1.0f - halves(run.y5.zw);
                    l.close();
                }
                if (!run.whole) continue;
                if (!GROUPS || depth == 0u) {
                    opaque = true;
                    break;
                }
                covered = true;
            } else if ((piece.y & 3u) == 2u) {
                const float fade = asfloat(piece.w);
                float seen = fade;
                float4 there = float4(fade);
                bool none = false, full = fade == 1.0f;
                [ForceUnroll] for (uint k = 0u; k < 2u; ++k) {
                    const uint by = (piece.z >> (16u * k)) & 0xFFFFu;
                    if (by == 0u) continue;
                    const Shown run = Shown(by - 1u, tile, lane);
                    const float4 c = halves(run.y5.xy);
                    const bool light = k == 1u && (piece.y & 4u) != 0u;
                    const float lit = c.x * kLight.x + c.y * kLight.y + c.z * kLight.z;
                    seen *= light ? lit : c.w;
                    there *= light ? float4(lit) : halves(run.y5.zw);
                    stored = stored || run.pixels;
                    full = full && run.whole && !light;
                    none = none || (!run.pixels && all(run.y5 == 0u));
                }
                over[depth] = l;
                solid[depth] = full;
                starts[depth] = piece.y >> 8;
                ++depth;
                l = Level(seen, there);
                covered = none;
            } else {
                const Level in_ = l;
                --depth;
                l = over[depth];
                l.color += l.left * (min(in_.color, float3(1.0f)) * in_.seen);
                l.left *= 1.0f - (1.0f - in_.left) * in_.seen;
                l.points *= 1.0f - (1.0f - in_.points * in_.open) * in_.let_;
                l.close();
                covered = covered && solid[depth];
                if (!covered) continue;
                if (depth == 0u) {
                    opaque = true;
                    break;
                }
            }
            if (covered) next = starts[depth - 1u] + 1u, end = pieceOf(next - 1u).x;  // on to where the group starts
        }
        if (opaque) break;
        if (end == 0u) break;
        if (lane == 0u) sLive = 0u, sOpen = 0u;
        GroupMemoryBarrierWithGroupSync();
        const uint k = lane / each, here = min(RUNS && next != 0u ? end - pieceOf(next - 1u).x : end, most);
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
                if ((found.x & LAYER_OPAQUE) == 0u || asfloat(row.color.w) != 1.0f || (SHADES && PAINT_BLEND(row.what()) != BLEND_NORMAL)) InterlockedOr(sOpen, 1u << k);
            }
            sTiles[lane] = found;
        }
        GroupMemoryBarrierWithGroupSync();
        const uint closed = ~sOpen & ((1u << here) - 1u);
        uint live = sLive;
        if (closed != 0u) live &= (2u << firstbitlow(closed)) - 1u;
        stored = stored || live != 0u;
        for (; live != 0u && l.open > 0.0f; live &= live - 1u) {
            const uint of = firstbitlow(live);
            const Row row = rowOf(end - 1u - of);
            uint4* place = placeOf(row);
            const float2 p = layerPoint(place, pixel);
            const int2 at = cellTile(p), own = at - sFrom[of];
            const uint2 found = sTiles[each * of + SIDE * uint(own.y) + uint(own.x)];
            if (all(found == 0u)) continue;
            uint* w = (uint*)(uint64_t(found.x & ~15u) | (uint64_t(found.y) << 32));
            const float4 v = layerPainted(row, layerIn<TURNS>(place, found.x & 15u, w, p - float2(LAYER_TILE * at)));
            const uint mode = SHADES ? PAINT_BLEND(row.what()) : BLEND_NORMAL;
            if (mode == BLEND_MULTIPLY) {
                l.left *= 1.0f - v.w + v.xyz;
                continue;
            }
            l.color += l.left * v.xyz;
            if (mode == BLEND_SCREEN) {
                l.left *= 1.0f - min(v.xyz, float3(v.w));
                continue;
            }
            l.left *= 1.0f - v.w;
            l.open *= 1.0f - v.w;
        }
        end -= here;
        if (closed != 0u) {
            if (!GROUPS || depth == 0u) {
                opaque = true;
                break;
            }
            covered = true, next = starts[depth - 1u] + 1u, end = pieceOf(next - 1u).x;
        }
        GroupMemoryBarrierWithGroupSync();  // the next round's words are over these
    }
    if (!opaque && g.base != 0u) {
        if (l.open > 0.0f) l.color += l.left * (float3(rowOf(g.base - 1u).color.xyz) * asfloat(0x33800000u)), l.left = float3(0.0f), l.open = 0.0f;
        opaque = true;
    }
    const uint4 y5 = packUnits(float4(clamp(l.color, float3(0.0f), float3(1.0f)), 1.0f - l.left.x), l.points * l.open);
    if (lane == 0u) g.records[tile] = stored ? uint4(opaque ? OVERLAY_OPAQUE : OVERLAY_STORED, first, 0u, 0u) : y5;
    if (!stored || any(own_ != pixel)) return;
    if (opaque) ((uint2*)(g.pixels + first))[lane] = y5.xy;
    else g.pixels[first + lane] = y5;
}

#define STACK(NAME, SIDE, TURNS, RUNS, GROUPS, SHADES) \
    [shader("compute")] [numthreads(256, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { stackTile<SIDE, TURNS, RUNS, GROUPS, SHADES>(group, lane); }

STACK(stack, 4u, false, false, false, false)
STACK(stackTurned, 5u, true, false, false, false)
STACK(stackRuns, 4u, false, true, false, false)
STACK(stackRunsTurned, 5u, true, true, false, false)
STACK(stackGroups, 4u, false, true, true, false)
STACK(stackGroupsTurned, 5u, true, true, true, false)
STACK(stackShades, 4u, false, true, true, true)
STACK(stackShadesTurned, 5u, true, true, true, true)
