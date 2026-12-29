//! targets spirv
// The places at which the light on the sheets of a frame with a shutter is asked (sheet.slang's SweptSheet), a dispatch for each sheet
// with a layer of groups for each moment.
//
//   csSweptCells   a group 8 x 8 tiles: the corners of those that the sheet's picture may show in about that moment
//   csSweptAsks    a group a tile, once the light at those has been made into what paper sends: which pixels ask for themselves, of the tiles
//                  that they can't answer for those that show the sheet then
//   csSweptPixels  their places
//
// No view has the cards, so nothing says here what hides them.
import palladion.gpu.push;
#include "surfaces.slang"
#include "moment_cards.slang"
#include "sheet_table.slang"

struct SweptFrame {
    uint cards;     // SweptSheets, which follow; after them the SheetThens, and then the words of the pictures' places
    uint thens;
    uint draws;     // of the scene: the first card's number among its things
    float faint;    // light that no one tells from none
};
SweptSheet* sheetsOf(SweptFrame* f) { return (SweptSheet*)(f + 1); }
SheetThen* thensOf(SweptFrame* f) { return (SheetThen*)(sheetsOf(f) + f->cards); }
uint* wordsOf(SweptFrame* f) { return (uint*)(thensOf(f) + f->thens); }
struct SweptPush {
    SweptFrame* frame;
    uint64_t* products;  // of the pictures, by their numbers
    LightPlaces* cells;
    [MayBeNullIn("csSweptCells")] LightPlaces* pixels;
    [MayBeNullIn("csSweptCells")] uint4* light;  // of the cells: paperRecord's
    uint sheet;
    uint card;           // in the scene
    uint room;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<SweptPush> g;

SheetThen thenOf(SweptSheet s, uint moment) { return thensOf(g.frame)[s.first + moment]; }
bool someAt(SweptSheet s, uint2 tile) {
    const uint word = cardTile(g.products, (uint4*)(wordsOf(g.frame) + s.table), tile).word;
    return (word & 7u) != LAYER_EMPTY;
}
// Whether its picture has anything over the pixels from `lo` to `hi` between the moments before and after; the first and the last answer for
// the shutter's ends too.
bool mayShow(SweptSheet s, uint moment, float2 lo, float2 hi) {
    float2 from = 1e30, to = -1e30;
    const uint first = max(moment, 1u) - 1u, last = min(moment + 1u, s.moments - 1u);
    const uint ends = s.moments > 1u && (moment == 0u || moment == s.moments - 1u) ? last + 1u : last;
    [loop] for (uint m = first; m <= ends; ++m) {
        const SheetThen then = m <= last ? thenOf(s, m) : thenOf(s, moment).before(thenOf(s, moment == 0u ? 1u : moment - 1u));
        [ForceUnroll] for (uint c = 0; c < 4u; ++c) {
            const float2 at = then.cell(float2((c & 1u) != 0u ? hi.x : lo.x, (c & 2u) != 0u ? hi.y : lo.y));
            from = min(from, at), to = max(to, at);
        }
    }
    const float2 a = max(from - 1.0, 0.0), b = min(to + 1.0, 1e6);
    if (any(a > b)) return false;  // beside it, or behind the camera
    const uint2 begin = uint2(a) / uint(LAYER_TILE), end = uint2(b) / uint(LAYER_TILE);
    const uint2 n = end - begin + 1u;
    if (n.x > 16u || n.y > 16u) return true;
    [loop] for (uint k = 0; k < n.x * n.y; ++k)
        if (someAt(s, begin + uint2(k % n.x, k / n.x))) return true;
    return false;
}
LightPlace placeAt(SweptSheet s, uint moment, float2 px, float wide, uint2 own) {
    LightPlace o = {};
    float3 normal, dx, dy;
    o.whose = kNoPlace;
    if (!thenOf(s, moment).at(px, o.at, normal, dx, dy)) return o;
    o.whose = ofSheet(g.frame->draws + g.card, s.moments > 1u ? moment : s.held != 0u ? kSheetMoments / 2u : kAllMoments);
    o.normal = octahedral(normal, 16);
    o.sides = packSides(fromOctahedral(o.normal, 16), dx * wide, dy * wide);
    if (any(o.sides != 0u)) o.clear = placeTurn(own, g.card, moment);
    return o;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csSweptCells(uint3 id : SV_DispatchThreadID) {
    const SweptSheet s = sheetsOf(g.frame)[g.sheet];
    if (any(id.xy >= s.across())) return;
    const uint2 tile = s.from() + id.xy;
    const float2 lo = float2(kSheetTile * tile);
    if (!mayShow(s, id.z, lo - 0.5, lo + float(kSheetTile) - 0.5)) return;
    // Each of the four tiles about a corner writes the same.
    [loop] for (uint c = 0; c < 4u; ++c) {
        const uint2 corner = tile + uint2(c & 1u, c >> 1u);
        placeList(g.cells)[s.place(corner, id.z)] = placeAt(s, id.z, float2(kSheetTile * corner), float(kSheetTile), corner);
    }
}

static const float kDisagree = .25;
static const uint kNarrowEdge = kEdgeAlike + 2u;  // to twice a tile's longer side on the sheet
// The moments beside this one are asked too: what one moment's few rays all miss the others' meet.
bool cantAnswer(SweptSheet s, uint2 tile, uint moment) {
    const uint first = max(moment, 1u) - 1u, last = min(moment + 1u, s.moments - 1u);
    [loop] for (uint m = first; m <= last; ++m) {
        float3 least = 1e30, most = 0.0;
        [loop] for (uint c = 0; c < 4u; ++c) {
            const uint4 r = g.light[s.place(tile + uint2(c & 1u, c >> 1u), m)];
            if ((r.w & kAnswered) == 0u) {
                if (m == moment) return true;
                continue;
            }
            const uint edge = r.w & kEdgeBits;
            if (edge != 0u && edge <= kNarrowEdge) return true;
            PaperLight one = PaperLight();
            one.add(r, 1.0);
            const float3 white = one.black + one.colour;
            least = min(least, white), most = max(most, white);
        }
        if (any(most - least >= max(kDisagree * most, g.frame->faint))) return true;
    }
    uint sides = 0u;
    [loop] for (uint k = 0; k < 16u; ++k) {
        const int2 corner = int2(tile) + cornerBeyond(k >> 2, k & 3u);
        if (any(corner < int2(s.from())) || any(corner > int2(s.from() + s.across()))) continue;
        const uint said = g.light[s.place(uint2(corner), moment)].w, edge = said & kEdgeBits;
        if ((said & kAnswered) != 0u && edge != 0u && edge <= kNarrowEdge) sides |= 1u << (k >> 2);
    }
    return goesThrough(sides);
}
groupshared uint groupShown[2];
groupshared uint groupOpen;
[shader("compute")]
[numthreads(8, 8, 1)]
void csSweptAsks(uint3 group : SV_GroupID, uint3 at : SV_GroupThreadID) {
    const SweptSheet s = sheetsOf(g.frame)[g.sheet];
    const uint2 tile = s.from() + group.xy, p = kSheetTile * tile + at.xy;
    const uint lane = sheetLane(p);
    if (lane < 2u) groupShown[lane] = 0u;
    // The corners know of most tiles that they do, or that they show nothing.
    const float2 lo = float2(kSheetTile * tile);
    if (lane == 0u) groupOpen = mayShow(s, group.z, lo - 0.5, lo + float(kSheetTile) - 0.5) && cantAnswer(s, tile, group.z) ? 1u : 0u;
    GroupMemoryBarrierWithGroupSync();
    if (groupOpen == 0u) return;
    if (mayShow(s, group.z, float2(p), float2(p))) InterlockedOr(groupShown[lane >> 5], 1u << (lane & 31u));
    GroupMemoryBarrierWithGroupSync();
    const uint2 shown = uint2(groupShown[0], groupShown[1]);
    if (lane == 0u && any(shown != 0u)) sheetAsk(g.pixels, s.tile(tile, group.z), shown);
}
groupshared SheetTile groupTile;
[shader("compute")]
[numthreads(8, 8, 1)]
void csSweptPixels(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const SweptSheet s = sheetsOf(g.frame)[g.sheet];
    const uint2 tile = s.from() + group.xy, p = kSheetTile * tile + uint2(lane & 7u, lane >> 3);
    if (lane == 0u) {
        SheetTile* to = sheetTiles(g.pixels) + s.tile(tile, group.z);
        groupTile = *to;
        if (any(groupTile.bits != 0u)) groupTile = takePlaces(g.pixels, groupTile), *to = groupTile;
    }
    GroupMemoryBarrierWithGroupSync();
    const float wide = float(1u << groupTile.level);
    const uint n = sheetTaken(g.pixels, groupTile, lane);
    if (n != ~0u) placeList(g.pixels)[n] = placeAt(s, group.z, float2(p) + .5 * wide, wide, p);
}
