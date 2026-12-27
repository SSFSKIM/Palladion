// The places at which the light of a frame's sheets is asked (sheet.slang), a dispatch for each sheet, a group a tile of the picture.
//
//   csSheetCells   the corners of the tiles in which the sheet shows, each for as much of it as a tile sees
//   csSheetPixels  after those have their answers: the pixels of the tiles that they can't answer for, each for itself
//
// A tile's corners can't answer for it where they disagree about a lamp by a quarter, or where some of a corner's rays passed and
// others met something whose shadow's edge there is narrow: four corners that agree on the grey of a net say nothing of its threads.
// Nor where the corners beyond it on two sides that face each other met such an edge: a thread's shadow goes on between them.
import palladion.gpu.push;
#include "sheet.slang"
#include "palladion/msaa.slang"
#include "card_cells.slang"

struct SheetCard {     // a card as a picture
    float3 depth;      // its plane's: times the pixel's middle, plus the last
    uint table;        // where its place's words are, from the first
};
struct SheetFrame {
    SurfaceCamera camera;
    uint2 size;        // of the picture
    uint cards;        // of the sheets, which follow; after them as many SheetCard, and then the words
    uint nodes;        // of lamps, whose shares are asked
};
Sheet* sheetsOf(SheetFrame* f) { return (Sheet*)(f + 1); }
SheetCard* cardsOf(SheetFrame* f) { return (SheetCard*)(sheetsOf(f) + f->cards); }
uint* wordsOf(SheetFrame* f) { return (uint*)(cardsOf(f) + f->cards); }
struct SheetPush {
    SheetFrame* frame;
    uint64_t* products;    // of the pictures, by their numbers; and then of the cells' shares, a node each
    LightPlaces* cells;
    [MayBeNullIn("csSheetCells")] LightPlaces* pixels;
    uint sheet;
    uint room;             // of the pixels' places
    uint shares;           // where the first is among `products`
    uint pad;
    DescriptorHandle<Texture2DMS<float>> depth;  // of what is opaque
};
[[vk::push_constant]] ConstantBuffer<SheetPush> g;

// Whether the sheet shows at a pixel: something of its drawing does, and nothing opaque is before all of it.
bool shows(uint2 p) {
    SheetFrame* f = g.frame;
    if (any(p >= f->size)) return false;
    const SheetCard c = cardsOf(f)[g.sheet];
    const LayerSpot spot = layerSpot(wordsOf(f), g.products, c.table, p);
    if (spot.word == 0u || (spot.word & 7u) == LAYER_EMPTY) return false;
    const float4 v = cardCells<false>(spot);
    if (!any(v > 0.0)) return false;
    const float z = dot(c.depth, float3(float2(p) + .5, 1.0)), reach = .5 * (abs(c.depth.x) + abs(c.depth.y));
    float behind = 1e30;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) behind = min(behind, loadMS(g.depth, int2(p), int(s)));
    return z + reach >= behind;
}
// For what a piece of the picture so many pixels wide sees about a place of it. A place that lies nowhere is not asked.
LightPlace placeAt(float2 px, float wide) {
    SheetFrame* f = g.frame;
    const Sheet s = sheetsOf(f)[g.sheet];
    LightPlace o = {};
    float3 way;
    float depth;
    o.whose = kNotAsked;
    if (!sheetPoint(f->camera, s, px, o.at, way, depth)) return o;
    o.whose = 0u;
    const float3 normal = dot(way, s.normal) > 0.0 ? -s.normal : s.normal;  // `sides` wants the side that is seen
    o.normal = octahedral(normal, 16);
    float3 across, down;
    sides(f->camera, way, depth, normal, across, down);
    o.clear = 0.0;  // no ray meets a sheet, and one that starts above it would move every shadow
    o.sides = packSides(fromOctahedral(o.normal, 16), across * wide, down * wide);
    return o;
}

groupshared uint groupShown[2];
bool gather(bool shown, uint lane) {
    if (lane < 2u) groupShown[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (shown) InterlockedOr(groupShown[lane >> 5], 1u << (lane & 31u));
    GroupMemoryBarrierWithGroupSync();
    return (groupShown[0] | groupShown[1]) != 0u;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csSheetCells(uint3 group : SV_GroupID, uint3 at : SV_GroupThreadID) {
    const Sheet s = sheetsOf(g.frame)[g.sheet];
    const uint2 tile = s.from() + group.xy;
    if (!gather(shows(kSheetTile * tile + at.xy), 8u * at.y + at.x) || any(at.xy > 1u)) return;
    // Each of the four tiles about a corner writes the same.
    const uint2 corner = tile + at.xy;
    placeList(g.cells)[s.place(corner)] = placeAt(float2(kSheetTile * corner), float(kSheetTile));
}

static const float kDisagree = .25;
static const uint kNarrowEdge = kEdgeAlike + 2u;  // to twice a tile's longer side on the sheet
bool cantAnswer(Sheet s, uint2 tile) {
    const uint4 place = uint4(s.place(tile), s.place(tile + uint2(1, 0)), s.place(tile + uint2(0, 1)), s.place(tile + 1u));
    [ForceUnroll] for (uint k = 0; k < 4; ++k)
        if (placeList(g.cells)[place[k]].whose == kNotAsked) return true;
    for (uint node = 0; node < g.frame->nodes; ++node) {
        uint* shares = (uint*)g.products[g.shares + node];
        for (uint lamp = 0; lamp < 3u; ++lamp) {
            float least = 1.0, most = 0.0;
            [ForceUnroll] for (uint k = 0; k < 4; ++k) {
                const float v = placeShare(shares, place[k], lamp);
                least = min(least, v), most = max(most, v);
                const uint edge = edgeOfPlace(shares[2u * place[k] + 1u], lamp);
                if (edge != 0u && edge <= kNarrowEdge) return true;
            }
            if (most - least >= kDisagree) return true;
            uint sides = 0u;
            [loop] for (uint k = 0; k < 16u; ++k) {
                const int2 corner = int2(tile) + cornerBeyond(k >> 2, k & 3u);
                if ((sides >> (k >> 2) & 1u) != 0u || any(corner < int2(s.from())) || any(corner > int2(s.from() + s.across()))) continue;
                const uint beyond = s.place(uint2(corner));
                if (placeList(g.cells)[beyond].whose == kNotAsked) continue;
                const uint edge = edgeOfPlace(shares[2u * beyond + 1u], lamp);
                if (edge != 0u && edge <= kNarrowEdge) sides |= 1u << (k >> 2);
            }
            if (goesThrough(sides)) return true;
        }
    }
    return false;
}
groupshared uint groupFirst;
[shader("compute")]
[numthreads(8, 8, 1)]
void csSheetPixels(uint3 group : SV_GroupID, uint3 at : SV_GroupThreadID) {
    const Sheet s = sheetsOf(g.frame)[g.sheet];
    const uint2 tile = s.from() + group.xy, p = kSheetTile * tile + at.xy;
    const uint lane = sheetLane(p);
    const bool some = gather(shows(p), lane);
    SheetTile o = { uint2(groupShown[0], groupShown[1]), 0u, 0u };
    if (lane == 0u) {
        groupFirst = ~0u;
        if (some && cantAnswer(s, tile)) {
            const uint n = countbits(o.bits.x) + countbits(o.bits.y);
            uint first;
            InterlockedAdd(g.pixels->count, n, first);
            if (first + n <= g.room) {  // or the frame is drawn again
                const uint last = first + n - 1u;
                // placed.slang's rows: a whole one, once there is a second.
                InterlockedMax(g.pixels->groups.x, min(last / 64u, kPlaceRow - 1u) + 1u);
                InterlockedMax(g.pixels->groups.y, last / (64u * kPlaceRow) + 1u);
                InterlockedMax(g.pixels->groups.z, 1u);
                o.first = groupFirst = first;
                sheetTiles(g.pixels, g.room)[s.tile(tile)] = o;
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (groupFirst != ~0u && sheetAsks(o, lane)) placeList(g.pixels)[groupFirst + sheetRank(o, lane)] = placeAt(float2(p) + .5, 1.0);
}
