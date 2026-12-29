// Motion blur from two views of a frame: each pixel's light at several instants of the shutter is looked up in the view
// nearest in time, at the place the surface seen there comes from (perf/tools/motionblur/motion_blur.cpp has the method,
// and its names are used here). The views have a margin round the picture, for what comes in during the shutter: all
// places and tiles are a view's, and only the picture and the overlay are without it.
//
//   csRefs    stores one view's textures where the later kernels find them (a push cannot hold two views')
//   csStill, csAlong, csAlongGlass, csPlain, csGeneral, csGlass   the picture, tone-mapped: a kernel for each kind of tile
//             (tile_class.slang), from the lists that shutter_tiles.slang's kernels have made. csAlong has no moments, but one read
//             for each column of texels that the way crosses. With BARE they have no code for an overlay
//   csCards   (view3d/moment_cards.slang) before the tiles are sorted: says of each what it has of the cards that are read as
//             pictures; csCovered where nothing but cards is seen; csAmong where something of the views may lie before one
//             (shutter_among.slang), csAmongStill where nothing moves there either
//   csOver, csOverGlass   the pixels under an overlay that is another one at another step: each step's over its own light
//   csSearch, csCount, csOpen   (MOTION, engine.shutter.motion's and engine.shutter.need's) which tiles want what lies under the nearest surfaces, before
//             any light is asked for, and their list
//
// UPRIGHT: csCovered and the kernels among cards alone, for a frame whose cards are all parallel to the picture.
//
// LIT_CARDS: those kernels, and csCardLightLit in the place of card_moments.slang's csCardLight, for a frame some of whose cards
// stand in the scene's light (view3d/sheet.slang). ONLY_CARDS: no others.
//
// GIVEN: the views are products of other nodes (view3d/shutter.h's engine.shutter.lookup): their light in the stored view's
// form, and each pixel's surfaces, from which their motion and nearness come. MOTION: the part that needs no light.
//
// SOLIDS: what solid stands at the picture's pixels at moments of the shutter, where nothing else of this file is an entry: solids.slang.
//
// AIRED: for a frame that has something in its air (view3d/air_knots.slang), whose views hold the light as it leaves things, and in the fourth number of S how near
// they are. AIR_OVER, with SOLIDS: the kernels that say what the air makes of it, air_over.slang.
//
// CODES, 8 or 10: a frame that nobody reads but an encoder ends in its samples of so many bits, and not in a picture first
// (engine.out.surface's linear plane, shaders/loop). The tiles that one read at a time answers and no overlay touches are
// written so by csStill, csAlong and csAlongGlass, all others by csCodes from the picture that their kernels stored. The
// samples are the same either way, but for a code here and there where a driver rounds one kernel's last places otherwise.
import palladion.gpu.push;
#if defined(UPRIGHT) || defined(LIT_CARDS)
#define ONLY_CARDS
#endif
#ifdef MOTION
#define GIVEN
#endif
#ifdef CODES
#define BARE
#endif
#ifdef AIRED  // the cards of a frame with something in its air are all in its views: none is read as a picture
#define NO_CARDS
#endif
#include "compose_step.slang"
#include "../common/palladion/msaa.slang"
#include "shutter_push.slang"
#include "tile_class.slang"
#include "../common/palladion/tile_list.slang"
#include "../view3d/glass_samples.slang"
#include "square_places.slang"
#ifdef CODES
#include "../loop/output_codes.slang"
#define ROW_CELLS_ONE
#include "../loop/row_cells.slang"
struct Coding {  // after Params
    VideoRows rows;
    uint2 extent;
    uint stride;  // words from a row to the next
    uint pad;
};
#endif
#include "../view3d/moment_cards.slang"
#include "../view3d/lined.slang"
#ifdef LIT_CARDS
#include "../view3d/cards_over.slang"
#endif

static const float kStill = 0.02;  // px
static const uint kOverlays = 8u;  // the moments of a shutter that an overlay is laid over: one of each, or fewer that stand for as many each

#ifdef GIVEN
struct ViewRef {
    float4 time;  // at, from, to
    uint4* samples;  // View's, of the light
    uint records;
    uint index;      // which of Params' depths is its own
    // Of its transparent layer, if it has one (engine.shutter.glass): the pixels that have some of it, whole, as a stored
    // view has them.
    uint wholeRecords;
    uint layered;
    uint4* wholeSamples;
    // The finished picture, the layer with it, in the tiles that some ALONG_GLASS tile reads (view3d/motion.slang's
    // csFinishGiven): the first view's alone.
    DescriptorHandle<Texture2D<float4>> sharpOw;
    DescriptorHandle<Texture2D<float4>> sharpS;
    DescriptorHandle<Texture2D<float4>> ow;
    // `s` has the coverage beside the radiance, so that with one light only it is read
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2D<float2>> motion0;  // the rest as below
    DescriptorHandle<Texture2D<uint2>> near0;     // one over the distance, and one more than the draw; 0 where nothing is
    DescriptorHandle<Texture2D<float2>> motion1;
    DescriptorHandle<Texture2D<float2>> near1;    // kNone at the edge of something solid before the layer, whose light is the whole pixel's
    DescriptorHandle<Texture2D<float4>> glass;
    DescriptorHandle<Texture2D<float4>> display;
    DescriptorHandle<Texture2D<float4>> wholeOw;
    DescriptorHandle<Texture2D<float4>> wholeS;
    DescriptorHandle<Texture2D<uint>> wholeEdge;
};
#else
struct ViewRef {
    float4 time;  // at, from, to
    uint* samples;  // the first view's, with several overlays: view3d/glass_samples.slang's list
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<float2>> motion0;  // of the solid surfaces
    DescriptorHandle<Texture2D<float2>> motion1;  // of the transparent ones
    // The depth as draw_code.slang keeps it, and the draw's code (view3d/draw_code.slang), below 0 where the pixel's samples differ.
    DescriptorHandle<Texture2D<float2>> near0;
    DescriptorHandle<Texture2D<float2>> near1;    // the same, no more than 0 where the layer has nothing; no code where sharpOw has none
    DescriptorHandle<Texture2D<float4>> glass;    // the transparent layer's radiance, and the coverage of what has it
    DescriptorHandle<Texture2D<float4>> display;  // its display-linear light, and what it takes of the light behind it
    // The first view's: its samples as the draws left them, and its pixels with a transparent surface as a frame of one step
    // has them (view3d/glass_pixel.slang).
    DescriptorHandle<Texture2DMS<float4>> raster;
    DescriptorHandle<Texture2D<float4>> sharpOw;
    DescriptorHandle<Texture2D<float4>> sharpS;
};
#endif
#include "../view3d/lines.h.slang"
#ifdef AIRED
#include "../view3d/air_knots.slang"
#endif
#ifdef AIR_OVER
#include "solids.h.slang"
struct LookupPush {  // cpp's air_over.cpp
    float* tables;
    Params* p;
    ViewRef* views;
    List* lists;
    uint* kinds;
    uint flags;
    uint room;         // for how many records there is, by 256
    SolidTile* tiles;  // [tile of the picture], as all that follows
    AirShutter* air;
    BodyAt* bodies;    // its bodies' products
    uint* words;       // air_knots.slang's
    uint* other;       // csAirTiles: what it asks of engine.solids; csAirPlace: the words that that left
    uint* queue;       // the tiles with something in their air
    uint4* knots;
    SolidAsked* asked;
    SolidPixel* solid;
};
#elif defined(SOLIDS)
#include "../view3d/moves.slang"
#include "solids.h.slang"
struct LookupPush {  // cpp's solids.cpp
    float* tables;
    Params* p;
    ViewRef* views;
    List* lists;
    uint* kinds;
    DrawMotion* draws[2];  // each view's, which say how near its things are at another moment
    uint* chunks;          // view3d::chunk_draws' words, which say whose a triangle is
    float scale;  // of those motions
    uint flags;        // from bit 12 on for how many tiles there is room
    float4* spans;     // [view][tile of the views]
    SolidTile* tiles;  // [tile of the picture]
    SolidAsked* asked; // [tile of the picture]
    uint* reader;      // the same, of one of the readers
    uint* queue;       // the tiles that are asked for
    SolidPixel* solid;
    VeilPixel* veil;
};
#else
struct LookupPush {
    float* tables;
    Params* p;
    ViewRef* views;
    [MayBeNullIn("csStill csAlong csAlongGlass csGeneral csGlass csPlain csCovered csAmong csAmongStill csOver csOverGlass csOverCards csPlaces csPlacesGlass")]  // read under UNDER
    uint* counts;   // the hidden pixels (list()); csCount's sums
#ifdef CODES
    uint2* cells;   // of 16 x 16 (row_cells.slang)
#else
    [MayBeNull] uint* over;  // a tiled overlay's tiles, or null (overlay_record.slang)
#endif
    [MayBeNullIn("csStill csAlong csAlongGlass csGeneral csGlass csPlain csCovered csAmong csAmongStill csOver csOverGlass csOverCards csPlaces csPlacesGlass")]  // read under UNDER
    uint* given;    // the tiles where what lies under the nearest surfaces is drawn: a draw's four words, a dispatch's, the tiles (x | y << 16)
    List* lists;    // [layer][view][near, far][tile]
    uint* kinds;    // [tile]
#ifdef CODES
    uint* bytes;    // the output's
#else
    [MayBeNull] uint4* overlay;  // the shutter's one overlay, or null; with several, `overlays`
#endif
    uint* queue;    // the tiles by what draws them: tile_list.slang's
    uint flags;
    uint which;     // the list (listOf)
    OverlayRef* overlays;
    [MayBeNullIn("csStill csAlong csAlongGlass csGeneral csGlass csPlain csCovered csAmong csAmongStill")]  // read with several overlays
    uint* varied;   // the pixels where the steps' overlays differ, as the hidden ones are listed
    DescriptorHandle<RWTexture2D<float4>> picture;
    DescriptorHandle<Texture2D<float4>> drawn;  // the same for csCodes to read
};
#endif
[[vk::push_constant]] ConstantBuffer<LookupPush> g;

#ifdef GIVEN
struct RefPush { uint4* to; uint2 pad; uint4 words[7]; };  // some of a record
#else
struct RefPush { uint4* to; uint2 first; uint4 a; uint4 b; uint4 c; uint4 d; uint4 e; uint4 time; uint2 samples; uint2 none; };
#endif
[[vk::push_constant]] ConstantBuffer<RefPush> ref;
[shader("compute")]
[numthreads(1, 1, 1)]
void csRefs() {
#ifdef GIVEN
    for (uint k = 0; k < 7u; ++k) ref.to[k] = ref.words[k];
#else
    ref.to[0] = ref.time;
    ref.to[1] = uint4(ref.samples, ref.first);
    ref.to[2] = ref.a;
    ref.to[3] = ref.b;
    ref.to[4] = ref.c;
    ref.to[5] = ref.d;
    ref.to[6] = ref.e;
#endif
}

struct OverlayPush { OverlayRef* to; [MayBeNull] uint4* pixels; [MayBeNull] uint4* tiles; };  // csOverlays reads through neither
[[vk::push_constant]] ConstantBuffer<OverlayPush> put;
[shader("compute")]
[numthreads(1, 1, 1)]
void csOverlays() {
    put.to->pixels = put.pixels;
    put.to->tiles = put.tiles;
}

// The pictures of the frame's lines, which are in none of the views given (view3d/lined.slang): over the light of the shutter's whole run they are
// laid last. For the frames that have some every kernel is made once more, with this true: the others pay nothing for them.
#if defined(GIVEN) && !defined(SOLIDS)
[SpecializationConstant] const bool kLines = false;
#endif

// The frame's cards that are read as pictures; only a frame that has some asks (kOverCards, and the kernels for them).
struct CardsRef {
    Cards* cards;
    DescriptorHandle<Texture2DMS<float>> depth;  // of the first view's samples, while the picture is made
    // Where the views' things lie among the cards, for each of `views`: a pixel's ranks, and the light of its nearer thing
    // where it has two, which the layer under the nearest surfaces does without.
    struct View {
        DescriptorHandle<Texture2D<uint>> ranks;
        DescriptorHandle<Texture2D<float4>> front;
    };
    View views[3];
    // And which of the cards that lean lie behind them; only where some do.
    struct Behind {
        DescriptorHandle<Texture2D<uint2>> of;
        uint2 pad;
    };
    Behind behind[3];
};
CardsRef* cardsRef() { return (CardsRef*)((uint4*)((OverlayRef*)(g.views + 3) + kOverlays) + 1); }  // behind the Filter
Cards* cardsOf() { return cardsRef()->cards; }
LinedRef* linedRef() { return (LinedRef*)(cardsRef() + 1); }
#ifdef AIRED
// What the air makes of the light at the pixel that is being drawn (view3d/air_knots.slang).
struct AiredRef { uint* words; uint4* knots; };
AiredRef* airedRef() { return (AiredRef*)(linedRef() + 1); }
static uint2 airPixel = uint2(~0u);
static uint airWord = 0u, airPart = ~0u;
static AirHere airHere;
static float gNear = 0.0;  // how near what was read last is
static float gMore = 0.0;  // and by how much the cover at which its light was sent, times that light, is more than what it covers times it, or less (airShows)
static float gShort = 0.0;  // and by how much that is less than its light at the most, where all of a place had it (sentAllAlong): what is shown as it is before it takes that
#include "../view3d/its_own.slang"
static float gSent = 0.0;  // of what is transparent there and all behind it: the cover at which it was sent, times it; 0 where nobody says
// Light is sent at a cover of no less than what it has, but where the air shows something as it is: a lit pane before that covers more than the mist leaves the
// light behind it.
bool airShows() { return (airWord & AIR_WIDE) != 0u; }
float sentMore(float sent, float4 ow, float3 s) {
    if (!(sent > 0.0)) return 0.0;
    const float more = sent - ow.w * lightLuminance(s);
    return airShows() ? more : max(more, 0.0);
}
void airOf(uint2 xy) {
    if (all(airPixel == xy)) return;
    const uint2 out = xy - g.p->margin, across = (g.p->size - 2u * g.p->margin + kTile - 1u) / kTile;
    airPixel = xy, airPart = ~0u, airMixed = false, airWord = airedRef()->words[out.y / kTile * across.x + out.x / kTile];
}
void airAt(uint2 xy, float t) {
    airOf(xy);
    if (airWord == 0u) return;
    const uint parts = airParts(airWord), part = min(uint(max(t, 0.0) * float(parts)), parts - 1u);
    if (part == airPart) return;
    airPart = part, airHere = AirHere(airedRef()->knots, airWord, xy - g.p->margin, t);
}
bool airEach() { return (airWord & AIR_EACH) != 0u; }
// Where the air is one for all distances it does to a read's sum what it does to each texel, but where it develops the light.
static bool airLater = false;
bool airOnce() { return airEach() && airFars(airWord) == 1u && airHere.mixed.x <= 0.0; }
// Over one thing's light, with what is left to say of its cover in gMore and gShort.
void airOver(inout float4 a, inout float3 b, float near) {
    const float own = lightLuminance(b), rest = own * saturate(1.0 - a.w);
    float4 s = float4(b, a.w * own);
    const AirKnot k = airHere.at(near);
    airMixed = airMixed || k.mixed > 0.0;
    airOverSum(k, airHere.wide, 1.0, a, s);
    b = s.xyz, gMore = s.w - a.w * lightLuminance(b);
    if (!airHere.wide) gMore = max(gMore, 0.0);
    gShort = airHere.wide ? max(lightLuminance(b) - s.w - airKeeps(k) * rest, 0.0) : 0.0;
}
// A read's sum of gMore and gShort, kept as its light is (Read) between what the four texels about the place have.
struct Less {
    float2 sum, low, high;
    [mutating] void add(float w, bool about) {
        const float2 its = float2(gMore, gShort);
        sum += w * its;
        if (about) low = min(low, its), high = max(high, its);
    }
    void close() { const float2 its = clamp(sum, low, high); gMore = its.x, gShort = its.y; }
};
// Whether a texel of a view is the edge of things that stand at distances of their own (its nearness is below 0), each with an air of its own.
bool airApart(float near) { return near < 0.0 && airFars(airWord) != 1u; }
// The light of such a texel, over each of its four samples; it has them, or would not say so.
void airOverSamples(ViewRef r, int3 on, out float4 a, out float3 b) {
    const uint first = (min(r.edge.Load(on), r.records) - 1u) * 4u;
    uint4 w[4];
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) w[j] = r.samples[first + j];
    float4 ow = float4(0), s = float4(0);
    float less = 0.0;
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) {
        const float2 last = unpackHalf2(w[j].w);
        float4 c = float4(unpackHalf2(w[j].x), unpackHalf2(w[j].y));
        float3 d = float3(unpackHalf2(w[j].z), last.x);
        airOver(c, d, last.y);
        ow += 0.25 * c, s += 0.25 * float4(d, gMore), less += 0.25 * gShort;
    }
    a = ow, b = s.xyz, gMore = s.w, gShort = less;
}
// How little of a read a texel is whose samples are not asked for: the air at their mean distance does for it.
static const float kAirLittle = 0.03;
// Between the four texels about `at`, whose middles are whole numbers, through the air that each has; `apart`: and that each of their samples has.
void airedBetween(ViewRef r, float2 at, bool apart, out float4 c, out float3 d) {
    c = float4(0), d = float3(0);
    const int2 from = int2(floor(at));
    const float2 f = at - float2(from);
    float2 less = float2(0);
    uint left = 0u;  // first all that has one air, and then the edges, however few of a group's pixels have some
    for (uint t = 0; t < 4u; ++t) {
        const uint2 to = uint2(t & 1u, t >> 1);
        const float2 of = lerp(1.0 - f, f, float2(to));
        const float share = of.x * of.y;
        if (share < 1e-3) continue;  // along a row or a column half of them are nothing
        const int3 on = int3(min(from + int2(to), int2(g.p->size) - 1), 0);
        float4 a = r.ow.Load(on);
        const float4 s = r.s.Load(on);
        if (apart && share > kAirLittle && airApart(s.w)) {
            left |= 1u << t;
            continue;
        }
        float3 b = s.xyz;
        airOver(a, b, abs(s.w));
        c += share * a, d += share * b, less += share * float2(gMore, gShort);
    }
    [loop] while (left != 0u) {
        const uint t = firstbitlow(left);
        left &= left - 1u;
        const uint2 to = uint2(t & 1u, t >> 1);
        const float2 of = lerp(1.0 - f, f, float2(to));
        const float share = of.x * of.y;
        float4 a;
        float3 b;
        const int3 on = int3(min(from + int2(to), int2(g.p->size) - 1), 0);
        airOverSamples(r, on, a, b);
        c += share * a, d += share * b, less += share * float2(gMore, gShort);
    }
    gMore = less.x, gShort = less.y;
}
#endif

uint tileCount() { return g.p->tiles.x * g.p->tiles.y; }
uint slotOf(uint view, uint layer, uint whole, uint tile) { return ((layer * 2u + view) * 2u + whole) * tileCount() + tile; }

#if !defined(MOTION) && !defined(NO_CARDS)
// ---- the cards' part of a tile
// The ranks (moment_cards.slang) of all that a tile's reads can meet in the views, the least and the most of them; and of the
// cards that lean those behind something of it, and those behind all.
uint4 ranksAbout(Cards* cards, uint tile, bool see) {
    const uint2 tiles = g.p->tiles;
    const float2 at = float2(tile % tiles.x, tile / tiles.x);
    uint4 all_ = uint4(kRankMask, 0u, 0u, ~0u);
    const bool one = (g.kinds[tile] & (kOne | kHeld)) != 0u;  // the first view's, for all of the shutter
    for (uint view = 0; view < (one ? 1u : g.p->views); ++view) {
        const float4 time = g.views[view].time;
        const float2 part = one ? float2(0.0, 1.0) : time.yz;
        const float f0 = (part.x - time.x) / (time.z - time.y), f1 = (part.y - time.x) / (time.z - time.y);
        for (uint layer = 0; layer < (see ? 2u : 1u); ++layer) {
            const List near = g.lists[slotOf(view, layer, one ? 1u : 0u, tile)];
            // A read takes the pixels round its place, but where nothing moves.
            const float more = near.longest < kStill ? 0.0 : 3.0 / float(kTile);
            for (uint m = 0; m < min(near.n & 0xffu, kMost); ++m) {
                const float2 d = -unpacked(near.v[m]) / float(kTile);
                const int steps = 1 + int(min((f1 - f0) * max(abs(d.x), abs(d.y)), 500.0));
                for (int i = 0; i <= steps; ++i) {
                    const float2 p = at + d * (f0 + (f1 - f0) * float(i) / float(steps));
                    const int2 lo = max(int2(floor(p + 0.01 - more)), int2(0)), hi = min(int2(floor(p + 0.99 + more)), int2(tiles) - 1);
                    for (int y = lo.y; y <= hi.y; ++y)
                        for (int x = lo.x; x <= hi.x; ++x) {
                            const uint t = uint(y) * tiles.x + uint(x);
                            uint4 span = uint4(cards->count | cards->count << 16u, uint3(0u));  // of what was not drawn
                            if (view == 0u || (g.kinds[t] & kSecond) != 0u) span = cards->spans[view * tileCount() + t];
                            all_ = uint4(min(all_.x, span.x & 0xffffu), max(all_.y, span.x >> 16u), all_.z | span.y, all_.w & span.z);
                        }
                }
            }
        }
    }
    return all_;
}
static const uint LIT_OVER_LINES = 1u;  // csCards' only flag
[shader("compute")]
[numthreads(64, 1, 1)]
void csCards(uint3 id : SV_DispatchThreadID) {
    Cards* cards = cardsOf();
    const uint tile = id.x, count = tileCount();
    uint* listed = cards->tiles + count;
    if (tile == 0u) listed[1] = 1u, listed[2] = 1u;
    if (tile >= count) return;
    cards->tiles[tile] = 0u;
    const int2 from = int2(tile % g.p->tiles.x, tile / g.p->tiles.x) * int(kTile) - int(g.p->margin);
    if (cards->words == 0u || any(from < 0) || any(from >= int2(cards->size))) return;
    const uint2 lo = uint2(from), hi = min(lo + kTile, cards->size);
    const uint4 ranks = ranksAbout(cards, tile, (g.kinds[tile] & kSees) != 0u);
    // The first card that hides the tile, and how far those before it go within the shutter.
    const float2 mid = 0.5 * float2(lo + hi) - 0.5;
    const bool leaning = cards->leaningCount != 0u;
    uint until = leaning ? cards->count : ranks.y, last = ~0u;
    float farthest = 0.0;
    bool hides = false, among = false, gap = false, cut = false, turns = false;
    uint* bins[4];
    [ForceUnroll] for (uint b = 0; b < 4u; ++b) {
        const uint2 at = min(lo / 8u + uint2(b & 1u, b >> 1u), (cards->size - 1u) / 8u);
        bins[b] = cards->bins + cards->stride() * (at.y * ((cards->size.x + 7u) / 8u) + at.x) + (cards->words > 1u ? 1u : 0u);
    }
    for (uint w = 0; w < cards->words && 32u * w < until && !hides; ++w) {
        uint bits = bins[0][w] | bins[1][w] | bins[2][w] | bins[3][w];
        while (bits != 0u) {
            const uint k = 32u * w + firstbitlow(bits);
            bits &= bits - 1u;
            if (k >= until) break;
            MomentCard* card = cards->of + k;
            if (leaning && card->cuts != 0u) {
                const uint whole = cardWhole(cards, card->cuts, float2(lo), float2(hi));
                if (whole == 0u) continue;
                cut = cut || whole == 1u;
            }
            if (leaning) {
                const uint own = card->leans;
                if (own != 0u ? (ranks.w >> (own - 1u) & 1u) != 0u : k >= ranks.y) {  // it lies behind all of the views
                    gap = true;
                    continue;
                }
                among = among || gap || (own != 0u && (ranks.z >> (own - 1u) & 1u) != 0u);
                if (own == 0u) among = among || k >= ranks.x;
            } else among = k >= ranks.x;
            last = k, turns = turns || cards->turns(k);
            // At the fastest it goes: a turn can leave the middle still. A slide alone has the same
            // motion at every corner. A corner that passes behind the camera needs all the moments.
            const float2 half_ = 0.5 * (float2(hi - lo) - 1.0);
            for (uint j = 0; j + 1u < kMoments; ++j) {
                const float4 a = card->turn[j], z = card->turn[j + 1u];
                const float2 d = (z.xy - a.xy) * mid.x + (z.zw - a.zw) * mid.y + card->from[j + 1u] - card->from[j];
                float most = dot(d, d);
                if (card->leans != 0u) {
                    const MomentPlace p = cardMoment(card, j), q = cardMoment(card, j + 1u);
                    most = 0.0;
                    [loop] for (uint c = 0u; c < 5u; ++c) {
                        const float2 on = c == 4u ? mid : mid + select(uint2(c, c >> 1u) & 1u == 0u, -half_, half_);
                        if (min(dot(p.bend, float3(on, 1.0)), dot(q.bend, float3(on, 1.0))) <= 1e-4) {
                            farthest = 1e6;
                            break;
                        }
                        const float2 way = q.at(on) - p.at(on);
                        most = max(most, dot(way, way));
                    }
                } else if (any(a != z)) {
                    const float2 u = (z.xy - a.xy) * half_.x, v = (z.zw - a.zw) * half_.y;
                    most = max(max(dot(d + u + v, d + u + v), dot(d - u - v, d - u - v)),
                               max(dot(d + u - v, d + u - v), dot(d - u + v, d - u + v)));
                }
                farthest = max(farthest, sqrt(most) / max(length(a.xy), 1e-6) * float(kMoments));
            }
            if (cardHides(cards, k, lo, hi)) {
                hides = true;
                break;
            }
        }
    }
    if (last == ~0u) return;
    // Close together as far as eight go, half as far as a view's instants, of which there are two at least: a line that goes
    // by a pixel is not as sharp as one at rest. What goes faster is a wider smear, which hides wider steps.
    const uint least = uint(clamp(ceil(min(2.0 * farthest / g.p->close, max(float(kMoments), farthest / g.p->apart))), 1.0, 64.0));
    const uint n = max(least == 1u ? 1u : 2u << firstbithigh(least - 1u), cut || turns ? kMoments : 1u);
    // The kernels of what cards lie over read none that is lit; lines there have to know what lies before them.
    const CardTile kind = among || (!hides && (g.flags & LIT_OVER_LINES) != 0u) ? CardTile::AMONG : hides ? CardTile::COVER : CardTile::OVER;
    cards->tiles[tile] = CardWord(kind, n, farthest < kStill, last + 1u, cut, turns).word;
    if (kind == CardTile::AMONG) return;
    uint place;
    InterlockedAdd(listed[0], 1u, place);
    listed[4u + place] = tile;
}
#endif

// ---------------------------------------------------------------- the layer under the nearest surfaces
// Where neither view shows what a place holds, the first view drawn without each pixel's nearest object may (view 2 of
// g.views). The picture's kernels, with UNDER, leave the few pixels that want it to csHidden, and open the tiles that
// each will read: only there is the layer drawn, between the two.
static const uint UNDER = 8u, kOpenHead = 8u, kPixelHead = 12u;
void open(int2 at) {
#ifndef SOLIDS
    const uint2 p = uint2(clamp(at, int2(0), int2(g.p->size) - 1)) / kTile;
    const uint tile = p.y * g.p->tiles.x + p.x;
#ifdef GIVEN
    if ((g.kinds[tile] & kOpened) == 0u) InterlockedOr(g.kinds[tile], kOpened);  // csCount and csOpen list them
#else
    uint had = g.kinds[tile], n;
    if ((had & kOpened) != 0u) return;
    InterlockedOr(g.kinds[tile], kOpened, had);
    if ((had & kOpened) != 0u) return;
    // Where the motions were given: a draw's four words, a dispatch's three, the tiles.
    InterlockedAdd(g.given[1], 1u, n);
    InterlockedAdd(g.given[4], 1u);
    g.given[0] = 6u;
    g.given[5] = 1u;
    g.given[6] = 1u;
    g.given[kOpenHead + n] = p.x | p.y << 16u;
#endif
#endif
}
void openAround(float2 at) {
    const float reach = g.p->tolerance + 2.0;  // the read there takes four pixels across
    const int2 lo = int2(floor(at - reach)), hi = int2(floor(at + reach));
    open(lo);
    open(int2(hi.x, lo.y));
    open(int2(lo.x, hi.y));
    open(hi);
}
void list(uint* to, uint2 xy) {
    uint n;  // a dispatch's three words, how many, the heads of fileLate's and askPlaces's lists, then the pixels
    InterlockedAdd(to[3], 1u, n);
    if (n % 256u == 0u) InterlockedAdd(to[0], 1u);
    to[1] = 1u;
    to[2] = 1u;
    to[kPixelHead + n] = xy.y << 16u | xy.x;
}
#ifndef SOLIDS
void hide(uint2 xy) { list(g.counts, xy); }  // where the counts were
#endif

// ---------------------------------------------------------------- the lookup
// With ONE_LIGHT defined (shutter_one.slang) no surface is display-referred: `ow` holds a pixel's radiance and the coverage of what has it, `s` is not
// bound, and the rest of the pixel is background. With NO_LIGHT every surface is: `ow` holds what is shown, `s` is not bound, and shutter_no_light.slang has
// the picture's kernels.
#if defined(ONE_LIGHT) || defined(NO_LIGHT)
static const bool kTwoLights = false;
#else
static const bool kTwoLights = true;
#endif
#ifdef NO_LIGHT
static const bool kLit = false;
#else
static const bool kLit = true;
#endif
#ifdef BARE
static const bool kBare = true;  // for tiles that no overlay has anything in
#else
static const bool kBare = false;
#endif
bool oneLight() { return !kTwoLights; }
void apart(inout float4 ow, inout float3 s) {
    if (!oneLight() || !kLit) return;
    s = ow.xyz;
    ow.xyz = (1.0 - ow.w) * float3(g.tables[0], g.tables[1], g.tables[2]);
}
// On the unordered pixel lists, neighbours need not be in the same run of overlays or even in tiles
// that use the same number of views. Their motion and depth reads can therefore name different textures.
// The light itself is read one view at a time (lightAt, findAt).
#ifdef GIVEN
// A given view's nearness, where a transparent layer is compared with it as that keeps its own (view3d/draw_code.slang).
static const uint KEPT = 64u;
float solidNear(ViewRef r, int3 p) {
    const uint2 v = nonuniform(r.near0).Load(p);
    if (v.y == 0u) return -1.0;
    const float near = asfloat(v.x);
    if ((g.flags & KEPT) == 0u) return near;
    const float2 depth = r.index == 0u ? g.p->depth.xy : g.p->depth.zw;
    const float range = g.p->range[r.index];
    return roundHalf(range > 0.0 ? 1.0 / (1.0 + (1.0 - depth.x - depth.y / near) * range) : depth.x + depth.y * near);
}
float4 storedLight(ViewRef r, int3 p) { return oneLight() ? r.s.Load(p) : r.ow.Load(p); }
#else
float solidNear(ViewRef r, int3 p) { return nonuniform(r.near0).Load(p).x; }
float4 storedLight(ViewRef r, int3 p) { return r.ow.Load(p); }
#endif
int3 clamped(float2 at) { return int3(clamp(int2(floor(at)), int2(0), int2(g.p->size) - 1), 0); }

// The transparent layer's where it has something, else the solid surface's.
float2 motionAt<let layer : uint>(ViewRef r, float2 at) {
    const int3 p = clamped(at);
    return layer == 1u && nonuniform(r.near1).Load(p).x > 0.0 ? nonuniform(r.motion1).Load(p) : nonuniform(r.motion0).Load(p);
}
// The same in a tile where all moves as one. Where nothing is seen it is what the background goes along with there: the
// longest that comes to the tile (Params' FOLLOWS).
float2 oneMotion<let layer : uint>(uint tile, float2 at) {
    const float2 own = motionAt<layer>(g.views[0], at);
    if ((g.p->flags & FOLLOWS) == 0u || any(own != 0.0) || g.views[0].near0.Load(clamped(at)).y != 0) return own;
    const float2 solid = unpacked(g.lists[slotOf(0, 0, 1, tile)].v[0]);
    return layer == 0u || any(solid != 0.0) ? solid : unpacked(g.lists[slotOf(0, 1, 1, tile)].v[0]);
}
static const float kNone = -2.0;  // farther than where nothing solid is; view3d/glass_pixel.slang's
float nearAt<let layer : uint>(ViewRef r, float2 at) {
    const int3 p = clamped(at);
    if (layer == 0u) return solidNear(r, p);
    const float near = nonuniform(r.near1).Load(p).x;
    return near > 0.0 ? near : kNone;
}
// The nearness of the transparent layer at `place` for the pixel `at`: its own where something solid hides the layer there.
float nearOf(ViewRef r, float2 at, float2 place) {
    const float near = nearAt<1>(r, place);
    if (near != kNone) return near;
    const float own = nearAt<1>(r, at);
    return nearAt<0>(r, place) > own ? own : kNone;
}
struct Bilinear { int2 a, b; float2 f; };
Bilinear bilinear(float2 at) {
    Bilinear r;
    const float2 p = clamp(at - 0.5, float2(0), float2(g.p->size - 1u));
    r.a = int2(p);
    r.b = min(r.a + 1, int2(g.p->size) - 1);
    r.f = p - float2(r.a);
    return r;
}
float4 read(DescriptorHandle<Texture2D<float4>> t, Bilinear b) {
    return lerp(lerp(t.Load(int3(b.a, 0)), t.Load(int3(b.b.x, b.a.y, 0)), b.f.x),
                lerp(t.Load(int3(b.a.x, b.b.y, 0)), t.Load(int3(b.b, 0)), b.f.x), b.f.y);
}
// A view's light at a place is read through Catmull and Rom's cubic: a linear read softens a thin line that moves by a few
// px, whose instants are few and hardly ever fall on the middle of a pixel.
struct Cubic { int2 at; float4 x, y; };
float4 cubic(float f) {
    const float b = 1.0 - f;
    return float4(-0.5 * f * b * b, 1.0 + f * f * (1.5 * f - 2.5), 1.0 + b * b * (1.5 * b - 2.5), -0.5 * b * f * f);
}
Cubic cubicAt(float2 at) {
    Cubic r;
    const float2 p = at - 0.5, low = floor(p);
    r.at = int2(low) - 1;
    r.x = cubic(p.x - low.x);
    r.y = cubic(p.y - low.y);
    return r;
}
int3 texel(Cubic q, uint j) { return int3(clamp(q.at + int2(j & 3u, j >> 2u), int2(0), int2(g.p->size) - 1), 0); }
bool innermost(uint j) { return j == 5u || j == 6u || j == 9u || j == 10u; }  // of the 16, the four about the place
float weight(Cubic q, uint j) { return q.x[j & 3u] * q.y[j >> 2u]; }
// The sum of such a read, kept between the least and the most of the four pixels about the place: beside something very
// bright the cubic would leave a dark line. `both`: there is an `s` to add.
struct Read { float4 c, low, high; float3 d, lowS, highS; };
Read reading() { return {float4(0), float4(1e30), float4(-1e30), float3(0), float3(1e30), float3(-1e30)}; }
void add<let both : bool>(inout Read r, Cubic q, uint j, float4 c, float3 d) {
    const float w = weight(q, j);
    const bool about = innermost(j);
    r.c += w * c;
    if (about) { r.low = min(r.low, c); r.high = max(r.high, c); }
    if (!both) return;
    r.d += w * d;
    if (about) { r.lowS = min(r.lowS, d); r.highS = max(r.highS, d); }
}
void close<let both : bool>(Read r, out float4 c, out float3 d) {
    c = clamp(r.c, r.low, r.high);
    d = float3(0);
    if (both) d = clamp(r.d, r.lowS, r.highS);
}
// A view's pixel: its solid surfaces, or with what is transparent in front of them where `whole`.
void pixelOf(ViewRef r, int3 on, bool whole, out float4 c, out float3 d) {
    d = float3(0);
    if (whole) {
#ifdef GIVEN
#ifdef AIRED
        const float4 s = r.wholeS.Load(on);
        c = r.wholeOw.Load(on), d = s.xyz, gSent = max(-s.w, 0.0);
#else
        c = oneLight() ? r.wholeS.Load(on) : r.wholeOw.Load(on);
        if (!oneLight()) d = r.wholeS.Load(on).xyz;
#endif
#else
        c = r.sharpOw.Load(on);
        if (!oneLight()) d = r.sharpS.Load(on).xyz;
#endif
        return;
    }
    c = storedLight(r, on);
#ifdef AIRED
    const float4 s = r.s.Load(on);
    d = s.xyz, gNear = s.w;
#else
    if (!oneLight()) d = r.s.Load(on).xyz;
#endif
}
// Whether the transparent layer has something at a pixel, the edge of something solid before it too.
#ifdef GIVEN
bool listed(ViewRef r, uint2 xy) { return r.layered != 0u && r.near1.Load(int3(xy, 0)).y != 0.0; }
#else
bool listed(ViewRef r, uint2 xy) { return (g.p->flags & LAYERED) != 0u && r.near1.Load(int3(xy, 0)).y != 0.0; }
#endif
// Whether its light is kept with what is transparent there alone: at the edge of something solid before that, in a given view.
#ifdef GIVEN
bool wholeThere(ViewRef r, int3 on) { return r.layered != 0u && r.near1.Load(on).x == kNone; }
#else
bool wholeThere(ViewRef r, int3 on) { return false; }
#endif
// Whether some transparent surface is display-referred, and whether nothing at all is, so that sharpOw holds radiance and
// the coverage of what has it.
static const uint DISPLAY_GLASS = 16u, SHARP_ONE = 32u;

// One of a pixel's four samples, in pixelOf's form.
void sampleOf(ViewRef r, int3 on, uint j, bool whole, out float4 c, out float3 d) {
#ifdef GIVEN
    const uint edge = whole ? r.wholeEdge.Load(on) : r.edge.Load(on);
    if (edge - 1u >= (whole ? r.wholeRecords : r.records)) {
        pixelOf(r, on, whole, c, d);
        return;
    }
    const uint4 w = (whole ? r.wholeSamples : r.samples)[(edge - 1u) * 4u + j];
    c = float4(unpackHalf2(w.x), unpackHalf2(w.y));
    d = float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
#ifdef AIRED
    gNear = gSent = unpackHalf2(w.w).y;  // each has the one that it is asked for
#endif
    if (!oneLight()) return;
    c.xyz = d;
    d = float3(0);
#else
    if (whole) {
        uint4 w;
        if (!getSample(r.samples, g.p->size, uint2(on.xy), j, w)) {
            pixelOf(r, on, true, c, d);
            return;
        }
        c = float4(unpackHalf2(w.x), unpackHalf2(w.y));
        d = oneLight() ? float3(0) : float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
        return;
    }
    const float4 v = loadMS(r.raster, on.xy, int(j));
    const bool lit = v.w > 0.0;
    c = lit ? float4(oneLight() ? v.xyz : float3(0), 1) : float4(oneLight() ? float3(0) : v.xyz, 0);
    d = lit && !oneLight() ? v.xyz : float3(0);
#endif
}

// `places` of a kernel: made for one read alone, for places alone, or for both.
static const uint ONE_READ = 0u, PLACES = 1u, BOTH = 2u;
#ifndef NO_LIGHT
// ---------------------------------------------------------------- a pixel's light over the shutter
// Each of the pixel's four places has its own, since a place's light goes through the view before the pixel is averaged. A kernel sums one
// of them at a time (place_picture.slang's IPlaces says why), or what one read for all four gives, which most pixels need no more than.
static const uint kPixel = 4u;  // beside the places' numbers: that read
struct Exposure {
    Parts all;
    float4 front;  // the cards over it (placePicture)
    // Of kPixel, how the light (its luminance) goes on from column to column and from row to row of the four texels about it. What changes
    // from one instant to the next and is the same over the shutter, as a pattern that goes by, needs no places.
    float across, down;
    float way;    // how far the fastest of what is seen goes over the whole shutter, px
    float bare;   // and for how much of the time nothing half transparent is before it
#ifdef AIRED
    float less;   // of its light, how much no place sends at the cover of the whole (gShort)
#endif
    bool missed;  // something went by between the instants
};
Exposure unexposed() {
    Exposure e;
    e.all = { float4(0), float4(0) }, e.front = float4(0), e.across = e.down = e.way = e.bare = 0.0, e.missed = false;
#ifdef AIRED
    e.less = 0.0;
#endif
    return e;
}
// The picture of what one read has summed over `m`; `near`: whether it can stand for that of its places: where the light of the four texels
// about it, which no place has more or less than, lies near enough together (alike.slang). How near is asked the less, the farther what is
// seen goes, up to where the preset asks no more: so nothing is seen of a border between the two, nor of the moment a thing comes to rest.
// Of one that has missed something there is no picture.
//
// The cover at which light was sent (place_picture.slang's C) is a place's, which a thing has or has not, and a read has only the texels' mean of
// it: half, of a lamp half a pixel wide. So where that goes by, and the pixel's light is as much on every side, each place had all of
// the lamp for a part of the time, and C is the light. Where the light ends in the pixel, or goes by no more than half of one, a part of its places
// had none. What the air shows as it is before light takes of its cover all along.
void sentAllAlong(inout Exposure e, float m) {
    const float half = 0.5 * (abs(e.across) + abs(e.down)), light = lightLuminance(e.all.s.xyz), even = saturate(1.0 - 3.0 * half / max(light, 1e-20)) * saturate(2.0 * e.way - 1.0);
#ifdef AIRED
    const float most = light - e.less;
#else
    const float most = light;
#endif
    e.all.s.w = lerp(e.all.s.w, max(e.all.s.w, most), even * saturate(e.bare / m)), e.bare = 0.0;
}
float3 onePicture(Exposure e, float m, out bool near) {
    sentAllAlong(e, m);
    const float half = 0.5 * (abs(e.across) + abs(e.down)), light = lightLuminance(e.all.s.xyz);
    const float3 seen = placePicture(e.all, m, e.front);
    near = !e.missed && apartOnScreen(max(light - half, 0.0), light + half, m / exposureOfLook(), seen) * saturate(1.0 - e.way / max(g.p->slow, 1e-6)) <= g.p->apartOnScreen;
    return seen;
}
// One instant's part of the exposure, `share` of it. During it the cards in front of all that the views show let `through`
// so much, `uneven` the variance of that within it, and what is seen goes `way` px on the screen; over all
// of the shutter it would go `whole` of them.
// `beside`: what else those cards show (CardsOver::beside).
struct Moment {
    float share; float through; float uneven; float2 way; float whole; float2 beside;
};
// An instant's light in the picture's form. `parted`: c and d are O with W and S already.
Parts placeFrom(float4 c, float3 d, Moment m, bool parted) {
    if (!parted) apart(c, d);
    Parts p = placeWith(c, d);
#ifdef AIRED
    p.s.w += gMore, gMore = 0.0;
#endif
    p = behindCards(p, m.through, m.uneven);
    if (m.beside.x > 0.0) p.s.w += besideCards(c.w, d, m.through, m.uneven, m.beside);
    return p;
}
// The same behind cards that let `through` so much of it. C is a mean of products, both of which they lessen: by the square of
// that, and where they let through now more and now less, by its variance too.
Parts behindCards(Parts p, float through, float uneven) {
    return { through * p.ow, p.s * float4(through, through, through, through * through + uneven) };
}
// What C has besides, the cards' own (CardsLit) apart, where some of those cards stand in the scene's light: of a moment at which both they
// and what lies behind them show, each one's cover times the other's light. Where they pass by and hide all of it there is none.
float besideCards(float cover, float3 light, float through, float uneven, float2 beside) {
    return beside.x * max(through - through * through - uneven, 0.0) * (lightLuminance(light) + cover * beside.y);
}
static const float2 kPlaces[4] = {float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875)};
// The place whose sample stands for a point of the pixel: of the sixteen squares of a pixel each place has four, its own and
// those beside it.
uint placeNear(float2 at) {
    const uint2 square = uint2(frac(at) * 4.0);
    return 0xfe7a5240u >> 2u * (4u * square.y + square.x) & 3u;
}
#endif

// The transparent layer's light at a place, and what it takes of the light behind it.
struct Layer { float4 ow; float3 s; float through; };
Layer noLayer() { return {float4(0), float3(0), 1.0}; }
Layer layerOf(float4 light, float4 display) {
    Layer to;
    to.ow = float4(display.xyz, light.w);
    to.s = light.xyz;
    to.through = 1.0 - ((g.flags & DISPLAY_GLASS) != 0u ? display.w : light.w);
    return to;
}
// What lies over a view's solid surfaces about a place.
//   Whole: each pixel's own layer, as all of it moves with what is under it.
//   Found: the transparent layer that was found there, over those no nearer than `near`.
//   Own: each pixel's own layer, where nothing was found there or nothing that can be read. It may be that something solid
//   hides the layer there, and beside that thing's edge it goes on. `near`: the nearness of what is seen at the pixel
//   itself, or more than any where the layer is known to be there.
//   Nothing: they are seen as they are.
enum Over { Nothing, Whole, Found, Own };

// Of a view's samples: where the layer under the first view's nearest surfaces was drawn over that one's (kOpened), only that one
// has them there.
static const uint kNowhere = 0u, kAll = 1u, kOpen = 2u, kNotOpen = 3u;
#ifdef AIRED
static bool airApartLater = false, airLeft = false;  // whether a texel whose samples have airs of their own is left for later, and whether the last one was
#endif
// What is read of a view about a place, `layered` with what lies over its solid surfaces: O with W, and S. Without, as the
// view keeps them (pixelOf).
struct Source {
    ViewRef r;
    Over over;
    Layer layer;
    float near;
    uint kept;     // where the view's samples are there to be read (samplesThere)
    bool there(int3 on) { return kept == kAll || (kept != kNowhere && isOpen(on.xy) == (kept == kOpen)); }
    // Of a texel, or of its sample `j`. True where something half transparent is before it.
    bool read<let layered : bool, let one : bool>(int3 on, uint j, out float4 a, out float3 b) {
        const bool whole = (layered && wholeThere(r, on)) || (over == Over.Whole && listed(r, uint2(on.xy)));
        if (one && there(on)) sampleOf(r, on, j, whole, a, b);
        else pixelOf(r, on, whole, a, b);
#ifdef AIRED
        gMore = gShort = 0.0, airLeft = false;
        if (whole) gMore = sentMore(gSent, a, b);
        else if (airEach() && !airLater) {
            if (!one && airApartLater && airApart(gNear)) {
                airLeft = true;
                return false;
            }
            airOver(a, b, abs(gNear));
        }
#endif
        if (!layered) return whole;
        return under<one>(on, j, whole, a, b);
    }
#ifdef AIRED
    // Of a texel that was left (airLeft).
    bool readApart<let layered : bool>(int3 on, out float4 a, out float3 b) {
        airOverSamples(r, on, a, b);
        if (!layered) return false;
        return under<false>(on, 0u, false, a, b);
    }
#endif
    // What was read, under the layer that lies over it there.
    bool under<let one : bool>(int3 on, uint j, bool whole, inout float4 a, inout float3 b) {
        apart(a, b);
        bool covered = over == Over.Found && solidNear(r, on) <= near;
#ifndef GIVEN
        // At the edge of something solid before the layer a texel's nearest surface says nothing of a sample that lies beside that: the
        // view's finished samples do, which are other ones where the layer is over them.
        uint4 own;
        if (one && (over == Over.Found || over == Over.Own) && there(on) && listed(r, uint2(on.xy)) && getSample(r.samples, g.p->size, uint2(on.xy), j, own)) {
            float4 c;
            float3 d;
            sampleOf(r, on, j, true, c, d);
            apart(c, d);
            if (over == Over.Own) {
                a = c;
                b = d;
                return true;
            }
            covered = any(abs(c - a) > 0.002 * (abs(a) + 0.05)) || any(abs(d - b) > 0.002 * (abs(b) + 0.05));
            if (!covered) return false;
        }
#endif
        Layer before = layer;
        if (over == Over.Own) {
            const float its = r.near1.Load(on).x;
            covered = its > 0.0 && its < near;
            if (covered) {
                float4 display = float4(0);
                if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(on);
                before = layerOf(r.glass.Load(on), display);
            }
        }
        if (!covered) return whole;
#ifdef AIRED
        if (gMore > 0.0 || airShows()) {  // resolve_pixel.slang's stackOver
            const float open = before.through + before.ow.w;
            const float4 now = before.through * a + before.ow;
            float sent = a.w * lightLuminance(b) + gMore;
            if (open < 1.0) overItsOwn(b, sent, a, now);
            sent = now.w * lightLuminance(before.s) + open * before.through * sent;
            a = now, b = before.through * b + before.s, gMore = sentMore(sent, a, b);
            return true;
        }
#endif
        a = before.through * a + before.ow;
        b = before.through * b + before.s;
        return true;
    }
};
// A source over view r. Of each pixel's own layer it takes what is before the pixels about the place.
Source sourceOf(ViewRef r, float2 at, Over over, Layer layer, float near, uint kept) {
    const Cubic q = cubicAt(at);
    if (over == Over.Own)
        for (uint j = 0; j < 4u; ++j) near = max(near, solidNear(r, texel(q, 5u + (j & 1u) + 4u * (j >> 1u))));
    const Source from = {r, over, layer, near, kept};
    return from;
}
#ifndef NO_LIGHT
// What the j-th of the sixteen says of how the light goes on.
void goesOn(uint j, float light, inout float across, inout float down) {
    if (!innermost(j)) return;
    across += (j & 3u) == 2u ? 0.5 * light : -0.5 * light;
    down += j > 8u ? 0.5 * light : -0.5 * light;
}
// One read for the whole pixel, and how its light goes on across the four texels about the place, among which the pixel lies.
// `shows`: whether what is display-referred differs among the sixteen that it reads.
void readAt<let layered : bool>(Source from, float2 at, out float4 c, out float3 d, out float across, out float down, out bool shows, out bool bare) {
    static const bool both = layered || kTwoLights;
    const Cubic q = cubicAt(at);
    Read all = reading();
    across = 0.0, down = 0.0, shows = false, bare = true;
    float3 first = float3(0);
#ifdef AIRED
    Less less = { float2(0), float2(1e30), float2(-1e30) };
    uint left = 0u;  // the texels that are left for later
    const bool once = !layered && from.over != Over.Whole && airOnce();
    airLater = once;
#endif
    // All sixteen are asked for before the first is waited for: row after row is faster at 1080p, but takes half as long again at 2160p.
    for (uint j = 0; j < 16u; ++j) {
        float4 a;
        float3 b;
#ifdef AIRED
        airApartLater = abs(weight(q, j)) > kAirLittle;  // never the first one's
#endif
        const bool half = from.read<layered, false>(texel(q, j), 0u, a, b);
#ifdef AIRED
        if (airLeft) {
            left |= 1u << j;
            continue;
        }
        less.add(weight(q, j), innermost(j));
#endif
        if (half) bare = false;
        add<both>(all, q, j, a, b);
        if (both && j == 0u) first = a.xyz;
        else if (both && any(abs(a.xyz - first) > 0.01)) shows = true;
        goesOn(j, lightLuminance(both ? b : a.xyz), across, down);
    }
#ifdef AIRED
    // And then the edges, each pixel its own: hardly any has more than a few, but among a group's there is one at nearly every of the sixteen.
    [loop] while (left != 0u) {
        const uint j = firstbitlow(left);
        left &= left - 1u;
        float4 a;
        float3 b;
        if (from.readApart<layered>(texel(q, j), a, b)) bare = false;
        less.add(weight(q, j), innermost(j));
        add<both>(all, q, j, a, b);
        if (any(abs(a.xyz - first) > 0.01)) shows = true;
        goesOn(j, lightLuminance(b), across, down);
    }
#endif
    close<both>(all, c, d);
#ifdef AIRED
    less.close(), airLater = false;
    if (once) airOver(c, d, 0.0), across *= airHere.left.x, down *= airHere.left.x;
#endif
}
static const float kFarWay = 1.5;  // px: how far a read reaches
// An instant's light at a pixel, or at one of its places, which sees the view at `at`: by one read, or for a place by the sample
// that is there. A sample is of one surface, where a texel's mean or a read between texels has light that no surface has.
// A place takes the samples on the way that what it sees goes during the instant, a quarter of a pixel apart as they lie
// (of a picture of 1080 lines, as finer has its distances too).
void expose<let layered : bool, let places : uint>(Source from, float2 at, Moment moment, uint place, inout Exposure sum) {
    float4 c;
    float3 d;
    if (places == PLACES || (places == BOTH && place != kPixel)) {
        const uint n = clamp(uint(ceil(4.0 * length(moment.way) / g.p->unit)), 1u, 64u);
        for (uint i = 0; i < n; ++i) {
            const float2 on = at + ((float(i) + 0.5) / float(n) - 0.5) * moment.way;
            from.read<layered, true>(clamped(on), placeNear(on), c, d);
            gather(sum.all, placeFrom(c, d, moment, layered), moment.share / float(n));
        }
        return;
    }
    if (places != PLACES) {
        float across, down;
        bool shows, bare;
        uint reads = 1u;
        readAt<layered>(from, at, c, d, across, down, shows, bare);
        if (bare && moment.through == 1.0) sum.bare += moment.share;
#ifdef AIRED
        const float2 its = float2(gMore, gShort);
#endif
        sum.way = max(sum.way, moment.whole);
        if (from.there(clamped(at))) {  // what has no samples left has no places of its own
            sum.across += moment.share * moment.through * across;
            sum.down += moment.share * moment.through * down;
            // What is display-referred is averaged alike either way. But where it goes farther than a read reaches, one read a moment
            // leaves a comb of whatever is thin: three do, as far as the eye doesn't tell the instants apart (unit).
            const float far = length(moment.way);
            if (shows && g.p->slow > 0.0 && far > kFarWay) {
                if (far > kFarWay * g.p->unit) {
                    sum.missed = true;
                } else {
                    reads = 3u;
                    for (float side = -1.0; side < 2.0; side += 2.0) {
                        float4 c2;
                        float3 d2;
                        bool shows2, bare2;
                        readAt<layered>(from, at + side / 3.0 * moment.way, c2, d2, across, down, shows2, bare2);
#ifdef AIRED
                        sum.less += moment.share / 3.0 * moment.through * gShort;
#endif
                        gather(sum.all, placeFrom(c2, d2, moment, layered), moment.share / 3.0);
                    }
                }
            }
        }
#ifdef AIRED
        gMore = its.x, sum.less += moment.share / float(reads) * moment.through * its.y;
#endif
        gather(sum.all, placeFrom(c, d, moment, layered), moment.share / float(reads));
    }
}
#endif
// The transparent layer about a place that has the surface as near as `near`. Where something solid is before it the layer
// has nothing, though the surface goes on behind: such pixels are left out. `none`: all of them are.
struct Shares { int3 at[4]; float share[4]; bool none; };
Shares sharesOf(ViewRef r, Bilinear q, float near) {
    Shares to;
    float sum = 0.0;
    for (uint j = 0; j < 4u; ++j) {
        const bool2 far = bool2((j & 1u) != 0u, (j & 2u) != 0u);
        to.at[j] = int3(far.x ? q.b.x : q.a.x, far.y ? q.b.y : q.a.y, 0);
        to.share[j] = (far.x ? q.f.x : 1.0 - q.f.x) * (far.y ? q.f.y : 1.0 - q.f.y);
        if (r.near1.Load(to.at[j]).x <= 0.0 && solidNear(r, to.at[j]) > near) to.share[j] = 0.0;
        sum += to.share[j];
    }
    to.none = sum <= 1e-3;
    for (uint j = 0; j < 4u; ++j) to.share[j] /= max(sum, 1e-3);
    return to;
}
float4 read(DescriptorHandle<Texture2D<float4>> t, Shares q) {
    float4 sum = float4(0);
    for (uint j = 0; j < 4u; ++j) sum += q.share[j] * t.Load(q.at[j]);
    return sum;
}
float past(ViewRef r, float t) { return (t - r.time.x) / (r.time.z - r.time.y); }
bool inside(float2 p) { return all(p >= 0.0) && all(p < float2(g.p->size)); }

struct Hit { float2 at; float near; float2 motion; };  // the motion of what is seen there
// As floats. Packed, as the lists have them, they are fewer registers, so that more threads run at once: a third off the first pass at 1080p, and a
// quarter more at 2160p, where it waits for memory (docs/doperpowers/ledgers/2026-12-27-shutter-first-pass.md).
struct Motions { float2 v[kMost]; };
Motions motionsOf(uint slot, uint n) {
    Motions m;
    for (uint i = 0; i < n; ++i) m.v[i] = unpacked(g.lists[slot].v[i]);
    return m;
}
// What is at `at` when `f` intervals have gone since the view's instant, the nearest surface first. `own` holds the
// motions to start from and is left with those found. False: the view hides it, or has it outside the picture.
bool look<let layer : uint>(ViewRef r, float2 at, float f, uint slot, uint n, inout Motions own, inout Hit hit) {
    bool found = false;
    for (uint m = 0; m < n; ++m) {
        const float2 start = own.v[m];
        float2 q = at - f * start, lastPlace = float2(0), lastMotion = float2(0);
        for (uint i = 0; i < 4u; ++i) {
            if (found && all(abs(hit.at - q) < 0.75)) break;  // the place found so far, and seldom another one that lies behind it
            float2 v = motionAt<layer>(r, q);
            const float2 off = at - f * v - q;
            // On a face that turns from edge-on the motion changes faster than the place, and the plain step leads away
            // from what is sought: the last two reads tell how fast (Broyden's step).
            float2 p = q + off;
            if (i != 0u) {
                const float2 d = q - lastPlace, u = f * (v - lastMotion);
                const float dd = dot(d, d), den = dd + dot(d, u);
                if (den > 0.1 * dd) p -= u * (dot(d, off) / den);
            }
            lastPlace = q;
            lastMotion = v;
            if (all(abs(off) < 0.75)) {
                float2 on = q;
                if (i == 0u && between(start, v) > g.p->tolerance) {
                    // What creeps past something still has moved by less than a pixel here, and both have a place for it.
                    // The nearer one is seen, where a read there touches it.
                    const Bilinear b = bilinear(q);
                    float nearest = nearAt<layer>(r, q);
                    for (uint j = 0; j < 4u; ++j) {
                        const float2 beside = float2((j & 1u) != 0u ? b.b.x : b.a.x, (j & 2u) != 0u ? b.b.y : b.a.y) + 0.5;
                        const float near = nearAt<layer>(r, beside);
                        if (near > nearest) { nearest = near; on = beside; }
                    }
                    v = motionAt<layer>(r, on);
                    p = at - f * v;
                }
                uint nearest = m;  // of those listed, to the motion found: another one's surface is no start for this one
                float best = distance(v, unpacked(g.lists[slot].v[m]));
                for (uint j = 0; j < n; ++j) {
                    const float d = distance(v, unpacked(g.lists[slot].v[j]));
                    if (d < best) { best = d; nearest = j; }
                }
                own.v[nearest] = v;
                if (inside(p)) {
                    const float near = nearAt<layer>(r, on);
                    if (!found || near > hit.near) { found = true; hit.at = p; hit.near = near; hit.motion = v; }
                }
                break;
            }
            q = p;
        }
    }
    return found;
}
bool isOpen(int2 p) { return (g.kinds[uint(p.y) / kTile * g.p->tiles.x + uint(p.x) / kTile] & kOpened) != 0u; }
// What lies under the nearest surfaces at `at`, found from the motion `v` of what is seen beside them.
bool lookUnder(float2 at, float f, float2 v, inout Hit hit) {
    const ViewRef r = g.views[2];
    float2 q = at - f * v;
    for (uint i = 0; i < 4u; ++i) {
        const int3 on = clamped(q);
        if (!isOpen(on.xy)) return false;
        const float2 motion = r.motion0.Load(on), p = at - f * motion;
        if (all(abs(p - q) < 0.75)) {
            const Cubic c = cubicAt(p);
            if (!inside(p) || !isOpen(texel(c, 0u).xy) || !isOpen(texel(c, 3u).xy) || !isOpen(texel(c, 12u).xy) || !isOpen(texel(c, 15u).xy)) return false;
            hit.at = p;
            hit.near = solidNear(r, on);
            hit.motion = motion;
            return true;
        }
        q = p;
    }
    return false;
}
// Whether what has the depth `far` lies behind what has `near`, by more than one object's own depth would explain.
float nearnessOf(float kept) { return kept < 0.0 ? 0.0 : kept + g.p->far; }
bool behind(float far, float near) { return nearnessOf(near) - nearnessOf(far) > 0.02 * nearnessOf(near); }

#ifdef GIVEN
bool underThere(bool again) { return (g.flags & UNDER) != 0u; }
#else
bool underThere(bool again) { return again || (g.flags & UNDER) != 0u; }
#endif
// The layer's place at `t` of the shutter: where view `k` shows it, else where the other one does, else beside what hides it.
// Of a transparent one the place's nearness counts too, or kNone.
Hit place<let layer : uint, let again : bool>(uint k, uint tile, float2 at, float t, uint n, inout Motions own, float2 here, out uint from) {
    from = k;
    const ViewRef r = g.views[k];
    const float f = past(r, t);
    Hit hit = {at - f * here, 0.0, here};
    if ((g.kinds[tile] >> (16u + 2u * k + layer) & 1u) != 0u) {
        if (inside(hit.at)) {
            if (layer == 1u) hit.near = nearOf(r, at, hit.at);
            return hit;
        }
    } else if (look<layer>(r, at, f, slotOf(k, layer, 0, tile), n, own, hit)) return hit;
    if (g.p->views > 1u) {
        const uint j = 1u - k, slot = slotOf(j, layer, 1, tile), count = g.lists[slot].n & 0xffu;
        const ViewRef o = g.views[j];
        Motions all = motionsOf(slot, count);
        if (look<layer>(o, at, past(o, t), slot, count, all, hit)) {
            from = j;
            // A transparent surface that this view would show, since nothing is before it there, is not there. (A line on a
            // pane's edge is as near as the pane.)
            if (layer == 1u) {
                const float2 q = at - f * hit.motion, before = nonuniform(r.near1).Load(clamped(q));
                if (solidNear(r, clamped(q)) < hit.near && (before.x <= 0.0 || behind(before.x, hit.near))) hit.near = kNone;
            }
            return hit;
        }
    }
    hit.at = at - f * here;
    if (layer == 1u && nonuniform(r.near1).Load(clamped(at)).x <= 0.0) {
        // `here` is of something solid. If that is before the transparent surface that lies beside it, it hides the surface
        // here in both views; if not, no transparent surface is known of.
        hit.near = nonuniform(r.near1).Load(clamped(hit.at)).x;
        if (hit.near <= 0.0 || hit.near >= solidNear(r, clamped(at))) hit.near = kNone;
        return hit;
    }
    const float2 beside = motionAt<layer>(r, hit.at);
    hit.motion = beside;
    if (layer == 1u) hit.near = nearOf(r, at, hit.at);
    if (layer == 1u) return hit;
    // What is seen here goes behind something there, in both views, and at `t` it has come out. It isn't what hides it: its
    // light is that of the view under it, else its own as it is seen here.
    const float near = nearAt<layer>(r, at), there = nearAt<layer>(r, hit.at);
    const bool comes = behind(near, there);
    if (comes) hit = {at, near, here};
    // More of the object that hides it, which is turning; or what lies behind it, which the layer under it has at the place
    // itself, and which is as far from there as the two have moved apart.
    if (underThere(again) && abs(f) * distance(beside, here) > g.p->tolerance && (comes || behind(there, near))) {
        const float2 farther = comes ? here : beside;
        const float gone = past(g.views[0], t);
        Hit under;
        if (!again) {
            openAround(at - gone * farther);
            from = 2u;
        } else if (lookUnder(at, gone, farther, under) && !(comes && behind(under.near, near))) {  // a thing that hides a part of itself isn't there at all
            from = 2u;
            return under;
        }
    }
    return hit;
}


// How many overlays the shutter has: with several, one for each step.
uint overlays() { return g.flags >> 16u; }
#ifndef SOLIDS
// The one at a moment.
uint4 overlayOf(uint moment, uint2 out, uint width) {
    const OverlayRef r = g.overlays[moment * overlays() / kOverlays];
    return r.pixels == nullptr ? uint4(0u) : overlayRecord(r.pixels, r.tiles, out, width);
}
#endif

// The part of the shutter that the light is of, for what is laid over it: all of it, but where the overlay is another one at another step.
static float2 linesDuring = float2(0.0, 1.0);
#ifdef GIVEN
// What stands still, as a frame of one step has it: the mean of the two views, which show the same but where a shadow moves
// over it.
View storedOf(ViewRef r) { return {r.samples, r.records, 1u, r.ow, r.s, r.edge}; }
View wholeOf(ViewRef r) { return {r.wholeSamples, r.wholeRecords, 1u, r.wholeOw, r.wholeS, r.wholeEdge}; }
// A stationary pixel keeps its exact samples. An overlay run can cover different fractions
// of the two halves, so its backdrop need not be the mean over the whole exposure.
static float firstShare = 0.5;
// Where the second view was not drawn (csNeed), the first one's.
uint viewsAt(uint2 xy) { return (g.kinds[xy.y / kTile * g.p->tiles.x + xy.x / kTile] & (kOne | kHeld)) != 0u ? 1u : 2u; }
void addSample(inout float4 ow, inout float3 s, View v, uint2 xy, uint j, float share) {
    const uint edge = v.edge.Load(int3(xy, 0));
    if (edge - 1u < v.records) {
        const uint4 w = v.samples[(edge - 1u) * 4u + j];
        ow += share * float4(unpackHalf2(w.x), unpackHalf2(w.y));
        s += share * float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
    } else {
        ow += share * v.ow.Load(int3(xy, 0));
        s += share * v.s.Load(int3(xy, 0)).xyz;
    }
}
#ifdef AIRED
// A sample that stands still, seen through the air of the part of the shutter that the light is of.
void addSampleInAir(inout float4 ow, inout float3 s, inout float more, View v, uint2 xy, uint j, float share) {
    float4 a = float4(0);
    float3 b = float3(0);
    addSample(a, b, v, xy, j, 1.0);
    const uint edge = v.edge.Load(int3(xy, 0));
    const float near = edge - 1u < v.records ? unpackHalf2(v.samples[(edge - 1u) * 4u + j].w).y : abs(v.s.Load(int3(xy, 0)).w);
    const uint parts = airParts(airWord);
    const uint first = min(uint(linesDuring.x * float(parts) + 0.01), parts - 1u), end = max(uint(ceil(linesDuring.y * float(parts) - 0.01)), first + 1u);
    [loop] for (uint k = first; k < end; ++k) {
        float4 c = a;
        float3 d = b;
        airAt(xy, (float(k) + 0.5) / float(parts));
        airOver(c, d, near);
        const float its = share / float(end - first);
        ow += its * c, s += its * d, more += its * gMore;
    }
}
#endif
void stillSample(bool glass, uint2 xy, uint j, out float4 ow, out float3 s) {
    ow = float4(0), s = float3(0);
    const uint views = viewsAt(xy);
#ifdef AIRED
    float more = 0.0;
    airOf(xy);
#endif
    [loop] for (uint k = 0; k < views; ++k) {
        const ViewRef r = g.views[k];
        const float share = views == 1u ? 1.0 : k == 0u ? firstShare : 1.0 - firstShare;
#ifdef AIRED
        if (glass && listed(r, xy)) {
            float4 a = float4(0);
            float3 b = float3(0);
            const View v = wholeOf(r);
            addSample(a, b, v, xy, j, 1.0);
            const uint edge = v.edge.Load(int3(xy, 0));
            const float sent = edge - 1u < v.records ? unpackHalf2(v.samples[(edge - 1u) * 4u + j].w).y : -v.s.Load(int3(xy, 0)).w;
            ow += share * a, s += share * b, more += share * sentMore(sent, a, b);
        } else if (airWord != 0u) addSampleInAir(ow, s, more, storedOf(r), xy, j, share);
#else
        if (glass && listed(r, xy)) addSample(ow, s, wholeOf(r), xy, j, share);
#endif
        else addSample(ow, s, storedOf(r), xy, j, share);
    }
#ifdef AIRED
    gMore = more;
#endif
}
// Whether that is known to be the same for all four.
bool stillOne(bool glass, uint2 xy) {
    bool one = true;
    const uint views = viewsAt(xy);
    [loop] for (uint k = 0; k < views; ++k) {
        const ViewRef r = g.views[k];
        const bool whole = glass && listed(r, xy);
        const uint edge = whole ? r.wholeEdge.Load(int3(xy, 0)) : r.edge.Load(int3(xy, 0));
        one = one && edge - 1u >= (whole ? r.wholeRecords : r.records);
    }
    return one;
}
#else
// The first view's own pixel at each of its samples, as a frame of one step has it.
// What glass_pixel.slang stores of a pixel or a sample.
void storedPixel(float4 a, float3 b, out float4 ow, out float3 s) {
    ow = a;
    s = b;
    if ((g.flags & SHARP_ONE) == 0u || !kLit) return;
    s = ow.xyz;
    ow.xyz = (1.0 - ow.w) * float3(g.tables[0], g.tables[1], g.tables[2]);
}
void storedPixel(ViewRef r, uint2 xy, out float4 ow, out float3 s) {
    float3 b = float3(0);
    if ((g.flags & SHARP_ONE) == 0u) b = r.sharpS.Load(int3(xy, 0)).xyz;
    storedPixel(r.sharpOw.Load(int3(xy, 0)), b, ow, s);
}
void stillSample(bool glass, uint2 xy, uint j, out float4 ow, out float3 s) {
    const ViewRef r = g.views[0];
    if (glass && listed(r, xy)) {
        uint4 own;
        if (getSample(r.samples, g.p->size, xy, j, own)) storedPixel(float4(unpackHalf2(own.x), unpackHalf2(own.y)), float3(unpackHalf2(own.z), unpackHalf2(own.w).x), ow, s);
        else storedPixel(r, xy, ow, s);
        return;
    }
    const float4 c = loadMS(r.raster, int2(xy), int(j));
    ow = c.w > 0.0 ? float4(0, 0, 0, 1) : float4(c.xyz, 0);
    s = c.w > 0.0 ? c.xyz : float3(0);
}
bool stillOne(bool glass, uint2 xy) {
    const ViewRef r = g.views[0];
    uint4 own;
    if (glass && listed(r, xy)) return !getSample(r.samples, g.p->size, xy, 0u, own);
    return r.near0.Load(int3(xy, 0)).y >= 0.0;  // motion.slang's
}
#endif
struct Samples { float4 ow[4]; float3 s[4]; };
Samples samplesOf<let glass : bool>(uint2 xy) {
    Samples to;
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) stillSample(glass, xy, j, to.ow[j], to.s[j]);
    return to;
}
// ---- the frame's lines
#if defined(GIVEN) && !defined(SOLIDS)
bool lined() { return kLines; }
// While the light is summed: what the pixel shows in each quarter of the shutter, as the lines' pictures have it, and how much of that is a transparent layer's
// before them, for of that they hide nothing. A line before which a bright ball passes takes nothing of the ball, and one behind glass nothing of the glass's light.
static float4 linesBehind = float4(0.0), linesBefore = float4(0.0);
static Parts linesFront = { float4(0.0), float4(0.0) };
static int linesGlassy = -1;  // whether some of them lie behind that layer; -1: nobody has looked
float seenOf(Parts p) { return max(lightLuminance(p.ow.xyz) + lightLuminance(p.s.xyz), 0.0); }
// The shares of what is seen from one time of the shutter to another.
float4 inQuarters(float from, float to) {
    const float4 begins = float4(0.0, 0.25, 0.5, 0.75), has = max(min(to, begins + 0.25) - max(from, begins), 0.0);
    return has / max(has.x + has.y + has.z + has.w, 1e-20);
}
// A view's own layer at a place, `share` of it; and last how much that hides.
Parts layerThere(ViewRef r, float2 at, float share) {
    const int3 p = clamped(at);
    if (r.near1.Load(p).x <= 0.0) return { float4(0.0), float4(0.0) };
    float4 display = float4(0);
    if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(p);
    const Layer l = layerOf(r.glass.Load(p), display);
    return { share * l.ow, share * float4(l.s, 1.0 - l.through) };
}
void linesBegin() { if (lined()) linesBehind = linesBefore = float4(0.0), linesFront = { float4(0.0), float4(0.0) }; }
// The pixel has got `light` for the time `lasts` about `t` from view `r`, with the layer that lies over its place `at` there, of which it shows `share`.
void linesPass(uint2 xy, float t, float lasts, float light, float share, ViewRef r, float2 at, Over over, Layer layer) {
    const float4 when = inQuarters(t - 0.5 * lasts, t + 0.5 * lasts);
    linesBehind += when * light;
    if (r.layered == 0u || over == Over.Nothing) return;
    if (linesGlassy < 0) linesGlassy = behindOf(linedAt(linedRef(), int2(xy - g.p->margin), float2(0.0, 1.0))) > 0.0 ? 1 : 0;
    if (linesGlassy == 0) return;
    Parts one = { share * layer.ow, share * float4(layer.s, 1.0 - layer.through) };
    if (over != Over.Found) one = layerThere(r, at, share);
    linesBefore += when * min(seenOf(one), light);
    gather(linesFront, one);
}
// Of the cards that are read as pictures, those that lie before the lines: what they show, and how much they let through; and that by how much of each picture
// of the lines is there then (`sent`). False: there are none.
bool linesAmong(uint2 xy, LinedHere here, out LinedFront front, out float left, out float4 sent) {
    front = { float4(0.0), float3(0.0), 1.0 }, left = 1.0, sent = float4(1.0);
#if !defined(BARE) && !defined(NO_CARDS)
    LinedRef* ref = linedRef();
    if ((ref->flags & LINED_CARDS) == 0u) return false;
    Cards* cards = cardsOf();
    const CardWord word = CardWord(cards->tiles[xy.y / kTile * g.p->tiles.x + xy.x / kTile]);
    if (word.word == 0u) return false;
    const uint2 pixel = xy - g.p->margin;
    const float away = awayOf(here), one = 1.0 / float(kMoments);
    const bool rests = word.still() && !word.cut(), still = rests && word.fixed();
    bool asked = false;
    CardsFront now = CardsFront();
    float4 covers = float4(0.0), through = float4(0.0);
    float leaves = 0.0;
    // At all of the cards' moments: at one for each part of the lines' an edge that goes by would be seen in four steps.
    [loop] for (uint j = 0; j < kMoments; ++j) {
        const uint q = j * LINE_PARTS / kMoments;
        const float from = max(linesDuring.x, one * float(j)), to = min(linesDuring.y, one * float(j + 1u)), lasts = to - from;
        if (lasts <= 0.0) continue;
        if (!still || !asked) {
            asked = true, now = CardsFront();
            const float t = 0.5 * (from + to);
            const uint v = t < 0.5 ? 0u : 1u;
            const float2 depth = v == 0u ? g.p->depth.xy : g.p->depth.zw;
            const float z = depth.x + ((ref->flags & LINED_PARALLEL) != 0u ? depth.y * away : depth.y / away);
            const uint until = cardRank(cards, v, z), behind = cardsBehind(cards, v, float2(xy), z);
            CardBits bits = CardBits(cards, pixel);
            [loop] while (now.left > 1.0 / 1024.0 && bits.more()) {
                const uint k = bits.next(), leans = cards->of[k].leans;
                if (leans != 0u ? (behind >> (leans - 1u) & 1u) != 0u : k >= until) continue;
                CardReader card = CardReader(cards, k);
                now.add(card.time(cards, pixel, still ? 0.5 : t, rests));
            }
        }
        front.ow += lasts * now.ow, front.s += lasts * now.s, leaves += lasts * now.left;
        [ForceUnroll] for (uint which = 0; which < kLined; ++which) {
            if ((ref->pictures >> which & 1u) == 0u) continue;
            const float cover = lasts * ref->light[LINE_PARTS * which + q].Load(int3(int2(pixel), 0)).a;
            covers[which] += cover, through[which] += cover * now.left;
        }
    }
    const float all_ = 1.0 / max(linesDuring.y - linesDuring.x, 1e-3);
    front.ow *= all_, front.s *= all_, left = all_ * leaves;
    sent = select(covers > 0.0, through / max(covers, 1e-20), left);
    return true;
#else
    return false;
#endif
}
// The lines over a pixel with what lies before them, `m` instants of its light having been summed: one answer for all of its places. It walks
// the cards, so a pixel asks once: a kernel that asked at each place's call held that walk five times over.
struct LinesHere {
    LinedHere of;
    float4 before;  // of the cards before them, what placePicture takes apart
};
LinesHere linesHere(float m, uint2 xy) {
    LinesHere to;
    const float4 behindThem = linesBehind, beforeThem = linesBefore;
    const float all = dot(behindThem, float4(1.0));
    Parts front = linesFront;
    linesBegin();
    LinedHere here = linedAt(linedRef(), int2(xy - g.p->margin), linesDuring);
    to.of = here, to.before = float4(0.0);
    if (!here.any) return to;
    const float behind = behindOf(here);
    if (all <= 0.0 && behind > 0.0 && g.views[0].layered != 0u) front = layerThere(g.views[0], float2(xy) + 0.5, m);  // nothing moves
    here.front = { behind / m * front.ow, behind / m * front.s.xyz, 1.0 - saturate(behind / m * front.s.w) };
    LinedFront cards;
    float4 sent;
    float open;
    bool among = false;
    if ((here.lines || here.glowAway != 0.0) && linesAmong(xy, here, cards, open, sent)) {
        here.front = { cards.ow + open * here.front.ow, cards.s + open * here.front.s, open * here.front.through };
        to.before = float4(cards.ow.xyz, max(1.0 - open - cards.ow.w, 0.0));
        among = all <= 0.0 && open > 1.0 / 1024.0;
    }
    [ForceUnroll] for (uint which = 0; which < kLined; ++which) {
        if (here.of[which].area <= 0.0) continue;
        if (all > 0.0) {  // what it hides of that, of all: as much as is there while it is
            // The light round lines lies there too, as much in every quarter: over what is all but black it is the most of it.
            const float4 those = max(behindThem - here.behind[which] * beforeThem, 0.0) + m * (lightLuminance(here.glow[0]) + lightLuminance(here.glow[1])) * inQuarters(linesDuring.x, linesDuring.y);
            float hides = 0.0;
            [ForceUnroll] for (uint q = 0; q < LINE_PARTS; ++q) hides += those[q] * linedCover(linedRef()->light[LINE_PARTS * which + q].Load(int3(int2(xy - g.p->margin), 0)));
            here.of[which].cover = min(here.of[which].cover * clamp(hides / max(here.of[which].cover * dot(those, float4(1.0)), 1e-20), 0.0, 8.0), 1.0);
        }
        // Among cards nobody has summed the light by quarters: what lies behind the lines is seen while the cards before them leave it.
        // The rest is as if they were sent as much as that is, so that a line of the colour of what is behind it is not seen.
        if (among) here.of[which].cover = here.of[which].takes = min(here.of[which].cover * min(sent[which] / open, 8.0), 1.0);
        here.of[which].sent = among ? open : sent[which];
    }
    to.of = here;
    return to;
}
// Over the sums `p` of `m` instants at a pixel, the farthest of their pictures first. Returns how much of what is behind them they leave.
// `over`: the cards over it (placePicture), of which they leave as much but for those that lie before them.
float linesOver(LinesHere lines, inout Parts p, inout float4 over, float m) {
    if (!lines.of.any) return 1.0;
    float3 O = p.ow.xyz / m + over.xyz, S = p.s.xyz / m;
    float W = p.ow.w / m, C = p.s.w / m;
    const float left = linesLaid(lines.of, O, W, S, C);
    const float4 before = min(lines.before, over);
    over = before + left * (over - before);
    p = { m * float4(O - over.xyz, W), m * float4(S, C) };
    return left;
}
#else
bool lined() { return false; }
void linesBegin() {}
float seenOf(Parts p) { return 0.0; }
static float4 linesBehind = float4(0.0);
float4 inQuarters(float from, float to) { return float4(0.0); }
void linesPass(uint2 xy, float t, float lasts, float light, float share, ViewRef r, float2 at, Over over, Layer layer) {}
struct LinesHere { uint none; };
LinesHere linesHere(float m, uint2 xy) { return { 0u }; }
float linesOver(LinesHere lines, inout Parts p, inout float4 over, float m) { return 1.0; }
#endif
void linesOver(LinesHere lines, inout Parts p) {
    float4 none = float4(0.0);
    linesOver(lines, p, none, 1.0);
}
#ifndef NO_LIGHT
// The air over all that a pixel has shown in `m` instants, in a tile where that is one (AIR_EACH says where not).
void airOver(inout Exposure e, float m, uint2 xy) {
#ifdef AIRED
    airAt(xy, 0.5);
    if (airWord == 0u || airEach()) return;
    sentAllAlong(e, m);
    const AirKnot k = airHere.at(0.0);
    airMixed = airMixed || k.mixed > 0.0;
    airOverSum(k, airHere.wide, m, e.all.ow, e.all.s);
    e.across *= k.left, e.down *= k.left;
#endif
}
void linesOver(LinesHere lines, inout Exposure e, float m) {
    sentAllAlong(e, m);  // what a line leaves of the light is no part of the time
    const float left = linesOver(lines, e.all, e.front, m);
    e.across *= left, e.down *= left;
}
// The places of a pixel over which nothing moves, which ask for its lines before all else: again for each part of the shutter.
interface IStill : IPlaces { [mutating] void begin(); }
// Those behind cards that let `through` so much of it all along, and its variance.
// `glass`: with what is transparent before it. A field, and not the type's: slangc took StillPlaces<false> for one made by an expression
// of the kernel's kind.
struct StillPlaces : IStill {
    bool glass;
    uint2 xy;
    float2 through;
    float3 light;  // of those cards, where lines lie over them too: else placePicture has it apart (frontOf)
    CardsLit lit;
    float2 beside;
    LinesHere lines;
    [mutating] void begin() { if (lined()) linesBegin(), lines = linesHere(1.0, xy); }
    Parts place(uint j) {
        float4 ow;
        float3 s;
        stillSample(glass, xy, j, ow, s);
        Parts p = placeWith(ow, s);
#ifdef AIRED
        p.s.w += gMore, gMore = 0.0;
#endif
        if (through.x != 1.0) p = behindCards(p, through.x, through.y);
        p.ow.xyz += light;
        if (lit.w > 0.0) {
            p.ow.w += lit.w, p.s.xyz += lit.s;
            if (through.y == 0.0) p = placeWith(p.ow, p.s.xyz);  // all of it rests: one instant
            else p.s.w += lit.c + besideCards(ow.w, s, through.x, through.y, beside);
        }
        if (lined()) linesOver(lines, p);
        return p;
    }
    bool one() { return stillOne(glass, xy); }  // what lines are over a pixel is over all of it
};
// Those among cards, which are walked through once for all.
struct AmongPlaces : IStill {
    Samples of;
    uint2 xy;
    LinesHere lines;
    [mutating] void begin() { if (lined()) linesBegin(), lines = linesHere(1.0, xy); }
    Parts place(uint j) {
        Parts p = placeWith(of.ow[j], of.s[j]);
        if (lined()) linesOver(lines, p);
        return p;
    }
    bool one() { return false; }
};
// What a run of steps sums of a place that holds still, by as many additions as where it moves.
struct RunOf<P : IPlaces> : IPlaces {
    P of;
    uint steps;
    Parts place(uint j) {
        const Parts one = of.place(j);
        Parts sum = one;
        for (uint k = 1; k < steps; ++k) gather(sum, one);
        return sum;
    }
    bool one() { return of.one(); }
};
#endif

// Whether the first view is enough for a tile: all of it moves alike there, or nothing.
bool onlyFirst(uint tile) { return (g.kinds[tile] & (kOne | kHeld)) != 0u; }
// The motions that a pixel's search in one view starts from.
struct Starts { Motions solid, glassy; float2 here, hereGlass; uint own, ownGlass; };
Starts startsOf<let kind : uint>(uint k, uint tile, uint2 xy) {
    const ViewRef r = g.views[k];
    const float2 at = float2(xy) + 0.5;
    const uint slot = slotOf(k, 0, 0, tile), slotGlass = slotOf(k, 1, 0, tile);
    Starts from;
    from.here = kind == PLAIN ? r.motion0.Load(int3(xy, 0)) : motionAt<0>(r, at);
    from.hereGlass = from.here;
    const bool glassy = kind == ALONG_GLASS || kind == GLASS || (kind == AMONG_CARDS && (g.kinds[tile] & kSees) != 0u);
    if ((g.kinds[tile] & kOne) != 0u) from.here = glassy ? oneMotion<1>(tile, at) : oneMotion<0>(tile, at);
    else if (kind == AMONG_CARDS && glassy && onlyFirst(tile)) from.here = motionAt<1>(r, at);
    from.own = kind == PLAIN ? 1u : g.lists[slot].n & 0xffu;
    from.ownGlass = kind == GLASS || kind == AMONG_CARDS ? g.lists[slotGlass].n & 0xffu : 0u;
    if (kind != PLAIN) from.solid = motionsOf(slot, from.own);
    if ((kind == GLASS || kind == AMONG_CARDS) && (g.kinds[tile] & kSees) != 0u) { from.glassy = motionsOf(slotGlass, from.ownGlass); from.hereGlass = motionAt<1>(r, at); }
    return from;
}
#if defined(MOTION) || defined(BARE) || defined(NO_CARDS)  // no tile that has some is bare
static const bool kCards = false;
Samples samplesAmong(uint2 xy, uint tile) { return samplesOf<false>(xy); }
#else
static const bool kCards = true;
// ---- cards that something of the views may lie before
// What the cards up to a rank show, and what they let through: at up to four ranks. Of a fifth, as at the next one before.
struct CardsTo {
    uint4 rank;  // ~0: none
    CardsFront of[4];
    __init() { rank = uint4(~0u); [ForceUnroll] for (uint i = 0; i < 4u; ++i) of[i] = CardsFront(); }
    [mutating] void keep(uint r, CardsFront light = CardsFront()) {
        if (any(rank == r)) return;
        const bool4 free = rank == ~0u;
        const bool4 take = bool4(free.x, free.y && !free.x, free.z && !free.y, free.w && !free.z);
        rank = select(take, uint4(r), rank);
        if (kMayLean) [ForceUnroll] for (uint i = 0; i < 4u; ++i) if (take[i]) of[i] = light;
    }
    CardsFront upTo(uint r) {
        const uint4 key = select(rank <= r, rank + 1u, uint4(0u));
        const uint nearest = max(max(key.x, key.y), max(key.z, key.w));
        if (nearest == 0u) return CardsFront();
        if (nearest == key.x) return of[0];
        if (nearest == key.y) return of[1];
        if (nearest == key.z) return of[2];
        return of[3];
    }
    // The bin alone gives upright stops. Compare the four ranks together, without reading the last
    // card or filtering those beyond the opacity cutoff.
    [mutating] void upright(uint2 xy, uint tile) {
        Cards* cards = cardsOf();
        const CardWord word = CardWord(cards->tiles[tile]);
        CardsFront sum = CardsFront();
        bool4 open = rank != ~0u;
        CardBits bits = CardBits(cards, xy - g.p->margin);
        while (any(open) && word.word != 0u && sum.left > 1.0 / 1024.0 && bits.more()) {
            const uint k = bits.next();
            if (k >= word.until()) break;
            const bool4 here = open & (rank <= k);
            [ForceUnroll] for (uint i = 0; i < 4u; ++i) if (here[i]) of[i] = sum;
            open = open & !here;
            if (!any(open)) break;
            CardReader card = CardReader(cards, k);
            sum.add(card.time(cards, xy - g.p->margin, 0.5, word.still()));
        }
        [ForceUnroll] for (uint i = 0; i < 4u; ++i) if (open[i]) of[i] = sum;
    }
    // Where a card can lean only one that shows here counts. Find the next such card behind the glass
    // and each sample while accumulating the light before it: read its filtered picture just once.
    [mutating] void leaning(uint2 xy, uint tile, float near, out uint glass, out uint solid[4]) {
        Cards* cards = cardsOf();
        const CardWord word = CardWord(cards->tiles[tile]);
        const uint2 pixel = xy - g.p->margin;
        const CardPlaces places = CardPlaces(cards, pixel, word);
        uint2 key[5];
        uint stop[5];
        CardsFront before[5];
        for (uint j = 0; j < 5u; ++j) {
            float z = 0.0;
            if (j != 0u) z = loadMS(cardsRef()->depth, int2(xy), int(j - 1u));
            else if (near > 0.0) z = cardDepthOf(cards, 0u, near);
            key[j] = uint2(word.until(), 0u);
            if (j == 0u ? near > 0.0 : z > 0.0)
                key[j] = uint2(cardRank(cards, 0u, z), cardsBehind(cards, 0u, float2(xy), z));
            stop[j] = word.until();
        }
        CardsFront sum = CardsFront();
        uint open = near > 0.0 ? 31u : 30u;
        CardBits bits = CardBits(cards, pixel);
        while (open != 0u && word.word != 0u && bits.more()) {
            const bool clear = sum.left > 1.0 / 1024.0;
            const uint k = bits.next();
            if (k >= word.until()) break;
            uint here = 0u;
            [ForceUnroll] for (uint j = 0; j < 5u; ++j)
                if ((open & (1u << j)) != 0u && places.under(k, key[j])) here |= 1u << j;
            // Past the cutoff the picture matters only where a stop still needs its coverage.
            if (!clear && here == 0u) continue;
            CardReader card = CardReader(cards, k);
            const CardShown v = card.time(cards, pixel, 0.5, word.still());
            if (v.none()) continue;
            [ForceUnroll] for (uint j = 0; j < 5u; ++j) {
                if ((here & (1u << j)) == 0u) continue;
                stop[j] = k;
                before[j] = sum;
            }
            open &= ~here;
            if (clear) sum.add(v);
        }
        // Keep the first four distinct ranks in sample order, glass first, not the order in which the cards were seen.
        for (uint j = near > 0.0 ? 0u : 1u; j < 5u; ++j) {
            const bool left = (open & (1u << j)) != 0u;
            if (left) keep(stop[j], sum);
            else keep(stop[j], before[j]);
        }
        glass = near > 0.0 ? stop[0] : kRankMask;
        [ForceUnroll] for (uint j = 0; j < 4u; ++j) solid[j] = stop[j + 1u];
    }
};
// A part of a texel or a pixel, `share` of it, with the cards that lie before it, and `layer` where it is behind that too,
// which itself lies behind the cards up to `glass`.
void cardsBefore(CardsTo cards, uint rank, float share, bool covered, uint glass, Layer layer, inout float4 a, inout float3 b) {
    const CardsFront all_ = cards.upTo(rank);
    if (covered && glass <= rank) {
        const CardsFront before = cards.upTo(glass);
        a = layer.through * all_.left * a + share * (before.left * layer.ow + before.ow + layer.through * (all_.ow - before.ow));
        b = layer.through * all_.left * b + share * (before.left * layer.s + before.s + layer.through * (all_.s - before.s));
        return;
    }
    if (covered) {
        a = layer.through * a + share * layer.ow;
        b = layer.through * b + share * layer.s;
    }
    a = all_.left * a + share * all_.ow;
    b = all_.left * b + share * all_.s;
}
// A pixel over which nothing moves, by its samples, each among the cards; `samplesOf` with them.
Samples samplesAmong(uint2 xy, uint tile) {
    const ViewRef r = g.views[0];
    // Keep the four samples in registers over the short upright walk. Where a card can lean, put
    // the read after the walk: the search for the stops already holds the light at each of them.
    Samples to;
    if (!kMayLean) to = samplesOf<true>(xy);
    float2 sheet = float2(0);
#ifdef GIVEN
    if (r.layered != 0u) sheet = r.near1.Load(int3(xy, 0));
#else
    if ((g.p->flags & LAYERED) != 0u) sheet = r.near1.Load(int3(xy, 0));
#endif
    CardsTo cards = CardsTo();
    uint glass;
    uint rank[4];
    if (kMayLean) cards.leaning(xy, tile, sheet.x, glass, rank);
    else {
        Cards* all_ = cardsOf();
        const CardPlaces places = CardPlaces(all_, xy - g.p->margin, CardWord(all_->tiles[tile]));
        glass = sheet.x > 0.0 ? places.next(cardRankOf(all_, 0u, sheet.x)) : kRankMask;
        if (sheet.x > 0.0) cards.keep(glass);
        for (uint j = 0; j < 4u; ++j) {
            rank[j] = places.until;
            const float z = loadMS(cardsRef()->depth, int2(xy), int(j));
            if (z > 0.0) rank[j] = places.next(cardRank(all_, 0u, z));
            cards.keep(rank[j]);
        }
        cards.upright(xy, tile);
    }
    // Where a card shows between the glass and what is solid there, the pixel's glass is taken as one sheet over both.
    const CardsFront before = cards.upTo(glass);
    bool between = false;
    for (uint j = 0; j < 4u; ++j) between = between || (rank[j] > glass && !cards.upTo(rank[j]).same(before));
    Layer layer = {float4(0), float3(0), 1.0};
    if (between) {
        float4 display = float4(0);
        if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(int3(xy, 0));
        layer = layerOf(r.glass.Load(int3(xy, 0)), display);
    }
    if (!kMayLean && between) to = samplesOf<false>(xy);
    for (uint j = 0; j < 4u; ++j) {
        if (kMayLean) stillSample(!between, xy, j, to.ow[j], to.s[j]);
        cardsBefore(cards, between ? rank[j] : min(rank[j], glass), 1.0, between, glass, layer, to.ow[j], to.s[j]);
    }
    return to;
}
#endif
// A tile's cards where they lie over all of the views: their mean light, and what they let through of the views' own from
// `from` to `to` of the shutter.
struct CardsOver {
    uint4 of;
    CardsLit lit;
    __init(uint2 pixel) {
        Cards* cards = cardsOf();
        of = cards->light[pixel.y * cards->size.x + pixel.x];
        lit = CardsLit();
        if (cards->sheets != 0u) lit = CardsLit(cards->light[(pixel.y + cards->size.y) * cards->size.x + pixel.x]);
    }
    // What those in the scene's light show, over the whole shutter; the others' is front().
    void show(inout Parts p) { p.ow.w += lit.w, p.s += float4(lit.s, lit.c); }
    // How much of what they hide is hidden by what stands in the scene's light, and how bright that is.
    float2 beside() { return lit.w > 0.0 ? float2(lit.w / max(1.0 - mean(), 1.0 / 255.0), lightLuminance(lit.s) / lit.w) : float2(0.0); }
    float3 light() { return float3(unpackHalf2(of.x), unpackHalf2(of.y).x); }
    float mean() { return unpackHalf2(of.y).y; }
    float4 front() { return float4(light(), max(1.0 - mean() - lit.w, 0.0)); }  // placePicture's: how much those take that aren't in its W
    float2 before(float t) {  // the sum up to there, and that of the squares
        const float at = t * float(kMoments);
        const uint whole = min(uint(at), kMoments - 1u);
        float2 sum = float2(0);
        [ForceUnroll] for (uint i = 0; i < kMoments; ++i) {
            const float v = float(of[2u + i / 4u] >> 8u * (i % 4u) & 0xffu) / 255.0;
            if (i <= whole) sum += (i < whole ? 1.0 : at - float(whole)) * float2(v, v * v);
        }
        return sum;
    }
    // Their mean over a part of the shutter, and the variance there: 0 where they let the same through all along.
    float2 through(float from, float to) {
        const float2 of = (before(to) - before(from)) / ((to - from) * float(kMoments));
        const float uneven = of.y - of.x * of.x;
        return float2(of.x, uneven > 1.0 / 4096.0 ? uneven : 0.0);
    }
};

// Where a view's samples are there.
uint samplesThere<let again : bool>(uint view) {
#ifdef GIVEN
    return kAll;
#else
    return !again || view == 1u ? kAll : view == 2u ? kOpen : kNotOpen;
#endif
}
// What the views show at a pixel at `t`, which is of view k's part of the shutter: where view `v` has the solid surface, and the transparent layer
// over that, at `sheet` of the view `seen`. False: both views hide it (never with `again`).
struct Found { uint v, seen; float2 at, sheet, motion; Over over; Layer layer; float near; };
bool findAt<let kind : uint, let again : bool>(uint k, uint tile, float2 at, float t, inout Starts starts, inout bool moved, out Found to) {
    const ViewRef r = g.views[k];
    const bool one = kind == AMONG_CARDS && onlyFirst(tile);
    uint from = k, fromGlass = k;
    Hit hit = {at - past(r, t) * starts.here, 0.0, starts.here};
    if (!one) hit = place<0, again>(k, tile, at, t, starts.own, starts.solid, starts.here, from);
    moved = moved || from != k || any(abs(hit.motion) > kStill);
    to.v = from, to.seen = k, to.at = hit.at, to.sheet = hit.at, to.motion = hit.motion, to.over = Over.Nothing, to.near = kNone;
    to.layer = noLayer();
    if (!again && from == 2u) return false;
    // csHiddenGlass and csOverGlass come to tiles that no transparent layer reaches too: those have the solid light alone.
    if ((kind != GLASS && kind != AMONG_CARDS) || (g.kinds[tile] & kSees) == 0u) return true;
    if (one) {
        to.over = Over.Own;  // which is each pixel's own, as it goes with what is under it
        to.near = 1e30;
        return true;
    }
    const Hit on = place<1, again>(k, tile, at, t, starts.ownGlass, starts.glassy, starts.hereGlass, fromGlass);
    moved = moved || fromGlass != k || any(abs(on.motion) > kStill);
    to.seen = fromGlass, to.near = on.near, to.sheet = on.at;
    // A turn for each view, since a texture's handle has to be the same for every thread that uses it. In a loop, and not
    // a branch for each, the reads are compiled once: they are most of what these kernels take to compile.
    if (on.near != kNone) {
        bool none = false;
        [loop] for (uint v = 0; v < g.p->views; ++v) {
            if (v != fromGlass) continue;
            const ViewRef of = g.views[v];
            const Shares q = sharesOf(of, bilinear(on.at), on.near);
            float4 display = float4(0);
            if ((g.flags & DISPLAY_GLASS) != 0u) display = read(of.display, q);
            to.layer = layerOf(read(of.glass, q), display);
            none = q.none;
        }
        to.over = none && from != 2u ? Over.Own : Over.Found;
        if (to.over == Over.Own) to.near = 1e30;
    } else if (from != 2u) {
        to.over = Over.Own;
        to.near = nearAt<0>(r, at);
    }
    return true;
}
#ifndef NO_LIGHT
// Adds a pixel's light at `t`, `share` of what is summed; `lasts`: how much of the shutter that stands for; the cards over
// all of the views let `through` so much then, and its variance, and show `beside` it what CardsOver says. `of`: the place, or kPixel.
bool lightAt<let kind : uint, let again : bool, let places : uint>(uint k, uint tile, float2 at, float t, float lasts, float share, float2 through, float2 beside, inout Starts starts, inout bool moved, uint of, inout Exposure sum) {
    const ViewRef r = g.views[k];
#ifdef AIRED
    airAt(uint2(at), t);
#endif
    const float interval = lasts / (r.time.z - r.time.y);
    Moment moment = {share, through.x, through.y, interval * starts.here, length(starts.here) / (r.time.z - r.time.y), beside};
    if (kind == PLAIN || kind == ALONG_GLASS || (g.kinds[tile] & kOne) != 0u) {
        moved = moved || any(abs(starts.here) > kStill);
        const float2 place = at - past(r, t) * starts.here;
        const Source from = {r, kind == GLASS || kind == ALONG_GLASS ? Over.Whole : Over.Nothing, noLayer(), 0.0, samplesThere<again>(k)};
        const float before = lined() ? seenOf(sum.all) : 0.0;
        expose<kind == GLASS, places>(from, place, moment, of, sum);
        if (lined()) linesPass(uint2(at), t, lasts, seenOf(sum.all) - before, share * through.x, r, place, from.over, noLayer());
        return true;
    }
    Found found;
    if (!findAt<kind, again>(k, tile, at, t, starts, moved, found)) return false;
    moment.way = interval * found.motion;  // the views' intervals are as long as each other
    moment.whole = length(found.motion) / (r.time.z - r.time.y);
    [loop] for (uint v = 0; v < (again ? 3u : 2u); ++v) {
        if (v != found.v) continue;
        const float before = lined() ? seenOf(sum.all) : 0.0;
        expose<kind == GLASS, places>(sourceOf(g.views[v], found.at, found.over, found.layer, found.near, samplesThere<again>(v)), found.at, moment, of, sum);
        if (lined()) linesPass(uint2(at), t, lasts, seenOf(sum.all) - before, share * through.x, g.views[v], found.at, found.over, found.layer);
    }
    return true;
}
#endif
uint instants(uint k, uint tile) { return g.kinds[tile] >> (8u * k) & 0xffu; }
// Into how many each of those `n` is parted for a pixel's place, whose light is no read about it but a sample, so that something thin
// that crosses it in between is missed: no farther apart than two thirds of a pixel, and closer where all goes but a part of one. `lasts`: how
// much of the shutter each stands for.
uint finer<let kind : uint>(uint k, uint tile, Starts starts, float lasts, uint n) {
    if (kind == PLAIN || (g.kinds[tile] & kOne) != 0u) return 1u;
    float most = dot(starts.here, starts.here);
    for (uint m = 0; m < starts.own; ++m) most = max(most, dot(starts.solid.v[m], starts.solid.v[m]));
    const float way = sqrt(most) * lasts / (g.views[k].time.z - g.views[k].time.y) / g.p->unit;
    return clamp(uint(ceil(max(1.5 * way, min(8.0 * way, 4.0 / float(n))))), 1u, 4u);
}
// The part of the shutter that a view is looked up for in a tile: its own half, or all of it.
float2 partOf(uint k, uint tile) { return onlyFirst(tile) ? float2(0.0, 1.0) : g.views[k].time.yz; }
#include "shutter_among.slang"
bool cardsMove(uint tile) { const CardWord word = CardWord(cardsOf()->tiles[tile]); return word.word != 0u && (!word.fixed() || word.cut()); }

#ifndef SOLIDS
// The whole shutter at once, where one view is enough and all moves as one: an image that moves along a line leaves in a pixel
// the image's integral along that line, which is a fixed weight for each texel about it. Along the line's longer side a column
// of texels has exactly the weight that the cubic filter has when it goes along the line; across, the hardware's filter reads
// the column where the line passes it. A way that shrinks goes over into the pixel itself, so nothing changes over between a
// short one and none. A clamp as with close().
float integral(float x) {  // the cubic filter's, from 0 to x
    const float a = min(abs(x), 2.0);
    const float r = a < 1.0 ? a * (1.0 + a * a * (0.375 * a - 0.8333333)) : -0.16666667 + a * (2.0 + a * (-2.0 + a * (0.8333333 - 0.125 * a)));
    return x < 0.0 ? -r : r;
}
struct Filter { DescriptorHandle<SamplerState> between; };  // after the overlays' records
static const int kColumns = 512;  // kFarthest's, and what the filter has past both ends
// What a kernel leaves of a pixel.
#ifdef CODES
groupshared float3 groupPicture[kTile * kTile];
groupshared uint groupLate;  // not 0: the tile isn't done yet (askPlaces)
static float3 left;          // what this thread has left
void leave(uint2 out, float3 linear) {
    const uint2 at = (out + g.p->margin) % kTile;
    const float3 kept = roundHalf3(linear);  // what the picture would hold
    left = kept;
    groupPicture[at.y * kTile + at.x] = CODES == 10 ? encodedValue(kept) : finalValue(kept);
}
struct Kept : IPicture {
    uint2 origin;
    float3 kept(uint2 xy) { return groupPicture[(xy.y - origin.y) * kTile + xy.x - origin.x]; }
    float3 linearAt(uint2 xy) { return float3(0); }  // no block asks for it
    float3 valueAt(uint2 xy) { return kept(xy); }
    float3 encodedAt(uint2 xy) { return kept(xy); }
};
// A tile's codes, once its threads have left their pixels: a group is one tile, which is one cell, and one square of the
// 10-bit samples (samples10.slang).
void codes(uint2 tile, uint i) {
    GroupMemoryBarrierWithGroupSync();
    const Coding to = *(Coding*)(g.p + 1);
    const Kept picture = { tile * kTile - g.p->margin };
    const uint2 even = (to.extent + 1u) & ~1u, place = uint2(i % (kTile / 4u), i / (kTile / 4u));
    const uint2 block = picture.origin / uint2(4u, 2u) + place;
    const bool mine = i < kTile * kTile / 8u && 4u * block.x < even.x && 2u * block.y < even.y;
    const uint chroma = even.y * to.stride;
    uint4 part = uint4(0u);
    if (CODES == 10) {
        Kept42 kept;
        if (mine) kept = keep42<8>(to.rows, block42(picture, to.extent, false, 4u * block.x, 2u * block.y), false, place, g.bytes, to.stride, block.y, block.x);
        GroupMemoryBarrierWithGroupSync();
        uint2 words[3];
        if (mine) {
            write42<8>(kept, false, place, int2(picture.origin / 2u), int2(even / 2u), g.bytes, to.stride, chroma, block.y, block.x, words);
            part = cellPart10(block, even.x, words);
        }
    } else if (mine) part = cellPart(block, even.x, nv12Block(picture, to.extent, to.rows, g.bytes, to.stride, chroma, block.y, block.x));
    closeCell<kTile * kTile / 8u>(g.cells, part, i, picture.origin.y / kTile * ((even.x + kTile - 1u) / kTile) + picture.origin.x / kTile);
}
#else
void leave(uint2 out, float3 linear) { g.picture[out] = roundHalf4(float4(linear, 1)); }
#endif
#ifdef NO_LIGHT
#include "shutter_no_light.slang"
#else
void readAlong<let whole : bool>(ViewRef r, DescriptorHandle<SamplerState> between, float2 at, float2 texel, bool apart, out float4 c, out float3 d) {
    d = float3(0);
#ifdef AIRED
    if (!whole && airEach() && airFars(airWord) != 1u) {
        airedBetween(r, at, apart, c, d);
        return;
    }
#endif
    const float2 on = (at + 0.5) * texel;
#ifdef GIVEN
    if (oneLight()) {
        c = whole ? r.sharpS.SampleLevel(between, on, 0.0) : r.s.SampleLevel(between, on, 0.0);
        return;
    }
#endif
    c = whole ? r.sharpOw.SampleLevel(between, on, 0.0) : r.ow.SampleLevel(between, on, 0.0);
#ifdef AIRED
    if (!whole) {
        const float4 s = r.s.SampleLevel(between, on, 0.0);
        d = s.xyz, gMore = gShort = 0.0;
        if (airEach()) airOver(c, d, 0.0);
        return;
    }
#endif
    if (!oneLight()) d = whole ? r.sharpS.SampleLevel(between, on, 0.0).xyz : r.s.SampleLevel(between, on, 0.0).xyz;
}
// `whole`: the finished picture, what is transparent with it, which is stored where such a tile reads (motion.slang's csFinish, csFinishGiven).
void lightAlong<let whole : bool>(ViewRef r, float2 at, float2 motion, inout Exposure sum) {
    // Where what is seen here at the shutter's two ends is in the view: `time` as along() has it.
    float2 a = at - 0.5 + r.time.x / (r.time.z - r.time.y) * motion, b = at - 0.5 - (1.0 - r.time.x) / (r.time.z - r.time.y) * motion;
    const bool steep = abs(b.y - a.y) > abs(b.x - a.x);
    if (steep) { a = a.yx; b = b.yx; }
    const bool back = a.x > b.x;
    if (back) { const float2 c = a; a = b; b = c; }
    const float way = b.x - a.x, least = 1.0 / 64.0, more = max(least - way, 0.0) * 0.5, slope = way > least ? (b.y - a.y) / way : 0.0;
    const float low = a.x - more, high = b.x + more, row = way > least ? a.y : 0.5 * (a.y + b.y), over = 1.0 / (high - low);
    const int first = int(floor(low)) - 1, last = min(int(floor(high)) + 2, first + kColumns - 1);
    const DescriptorHandle<SamplerState> between = ((Filter*)(g.overlays + kOverlays))->between;
    uint2 room;
    r.s.GetDimensions(room.x, room.y);
#ifndef GIVEN
    r.ow.GetDimensions(room.x, room.y);
#endif
    const float2 texel = 1.0 / float2(room), edge = float2(g.p->size - 1u);  // the textures may have more than the view, which nobody wrote
    Read all = reading();
    float cover = 0.0;       // C (place_picture.slang)
#ifdef AIRED
    float less = 0.0;        // gShort
#endif
    float aside[2] = {0.0, 0.0};  // the light half a pixel to either side, by a read for every few columns
    float held = 0.0;        // what the columns before have left for that
    const int few = max((last - first + 1) / 4, 2);
    for (int k = first; k <= last; ++k) {
        const float column = float(k), w = (integral(high - column) - integral(low - column)) * over;
        const float line = row + slope * (clamp(column, low, high) - low);
        float4 c;
        float3 d;
#ifdef AIRED
        const float gone = saturate((column - low) * over);  // each column is seen at a time of its own, through the air of that
        airAt(uint2(at), back ? 1.0 - gone : gone);
#endif
        readAlong<whole>(r, between, clamp(steep ? float2(line, column) : float2(column, line), float2(0.0), edge), texel, true, c, d);
        all.c += w * c;
        all.low = min(all.low, c);
        all.high = max(all.high, c);
        all.d += w * d;
        all.lowS = min(all.lowS, d);
        all.highS = max(all.highS, d);
        float4 ow = c;
        float3 s = d;
        apart(ow, s);
        cover += w * ow.w * lightLuminance(s);
#ifdef AIRED
        cover += w * gMore, less += w * gShort;
#endif
        if (lined() && !whole) {  // when that is here
            float4 parts;
            float before = integral(low - column);
            [ForceUnroll] for (uint q = 0; q < 4u; ++q) {
                const float then = integral(low - column + 0.25 * float(q + 1u) * (high - low));
                parts[q] = (then - before) * over, before = then;
            }
            linesBehind += max(lightLuminance(ow.xyz) + lightLuminance(s), 0.0) * (back ? parts.wzyx : parts);
        }
        held += w;
        if ((k - first) % few != few - 1 && k != last) continue;
        const float both = held;
        held = 0.0;
        [ForceUnroll] for (uint i = 0; i < 2u; ++i) {
            const float2 on = float2(column - 0.5 * float(few - 1), line + (i == 0u ? -0.5 : 0.5));
            readAlong<whole>(r, between, clamp(steep ? on.yx : on, float2(0.0), edge), texel, false, c, d);
            aside[i] += both * lightLuminance(oneLight() ? c.xyz : d);
        }
    }
    float4 c;
    float3 d;
    close<kTwoLights>(all, c, d);
    const float light = lightLuminance(oneLight() ? c.xyz : d);
    sum.across = aside[0] - light, sum.down = aside[1] - light;
    sum.across *= 2.0, sum.down *= 2.0;
    sum.way = distance(a, b);
    if (!whole || !listed(r, uint2(at))) sum.bare = 1.0;
    apart(c, d);
#ifdef AIRED
    gMore = 0.0, sum.less = max(less, 0.0);
#endif
    gather(sum.all, placeWith(c, d, max(cover, 0.0)));
}

// Leaves a pixel to csPlaces, which looks at its places one by one; `moved`: something goes by there. Where the kernel writes the tile's codes, those
// have to wait for that. The list is in one with list()'s, from the end of the room that both have.
static const uint kPlacesHead = 8u, kPlacesGroup = 64u, kNoneMoved = 1u << 15u;
uint placeListed(uint n) { const uint2 picture = g.p->size - 2u * g.p->margin; return kPixelHead + picture.x * picture.y - 1u - n; }
void askPlaces(uint2 xy, bool moved) {
    uint* to = g.varied + kPlacesHead;
    uint n;
    InterlockedAdd(to[3], 1u, n);
    if (n % kPlacesGroup == 0u) InterlockedAdd(to[0], 1u);
    to[1] = 1u;
    to[2] = 1u;
    g.varied[placeListed(n)] = xy.y << 16u | xy.x | (moved ? 0u : kNoneMoved);
#ifdef CODES
    InterlockedOr(groupLate, 1u);
#endif
}
// The tiles whose codes wait for that: a list of one class (tile_list.slang) from the fifth word of the pixels' lists on, whose tiles lie
// behind all of the pixels there may be. Not in the queue, which the same pass is drawn from.
void fileLate(uint2 tile) {
    uint* late = g.varied + 4;
    const uint2 picture = g.p->size - 2u * g.p->margin;
    uint n;
    InterlockedAdd(late[0], 1u, n);
    late[1] = 1u, late[2] = 1u, late[3] = kPixelHead - 4u + picture.x * picture.y;
    late[late[3] + n] = tile.y << 16u | tile.x;
}
// The overlay at a step of the shutter's, of whatever number it has.
uint4 overlayAt(uint moment, uint2 out, uint width) {
#ifdef BARE
    return uint4(0u);
#else
    if (overlays() > 1u) return overlayOf(moment, out, width);
    return g.overlay == nullptr ? uint4(0u) : overlayRecord(g.overlay, (uint4*)g.over, out, width);
#endif
}
bool cardsLieOver<let kind : uint>(uint tile) { return kCards && kind != AMONG_CARDS && kind != AMONG_STILL && (g.kinds[tile] & kOverCards) != 0u; }
// A pixel's light, or that of one of its places, over the steps from `first` to `end` of the shutter's kOverlays: their sum, or over all of
// them their mean, which needs no more moments than the view has instants. `hidden`: at one of them no view has it.
Exposure exposed<let kind : uint, let again : bool, let places : uint>(uint tile, uint2 xy, uint place, uint first, uint end, inout Starts starts, inout bool moved, inout bool hidden) {
    const bool all = end - first == kOverlays, one = onlyFirst(tile), over = all && cardsLieOver<kind>(tile);  // under more than one overlay cards are csOverCards'
    CardsOver cards;
    float2 beside = float2(0.0);
    if (over) cards = CardsOver(xy - g.p->margin), beside = cards.beside();
    const bool ofPlace = places == PLACES || (places == BOTH && place != kPixel);
    const float2 at = float2(xy) + (ofPlace ? kPlaces[place & 3u] : float2(0.5));
    static const uint half = kOverlays / 2u;
    Exposure sum = unexposed();
    for (uint j = all ? 0u : first; j < (all ? (one ? 1u : g.p->views) : end); ++j) {
        const uint k = all ? j : one ? 0u : j / half, every = one ? kOverlays : half;
        const float2 part = all ? partOf(k, tile) : float2(float(j), float(j + 1u)) / float(kOverlays);
        const float share = part.y - part.x;
        uint n = max(all ? instants(k, tile) : (instants(k, tile) + every - 1u) / every, 1u);
        if (all || j % half == 0u || (ofPlace && j == first)) starts = startsOf<kind>(k, tile, xy);
        if (ofPlace) n *= finer<kind>(k, tile, starts, share / float(n), n);
        for (uint i = 0; i < n; ++i) {
            float2 through = float2(1, 0);
            if (over) through = cards.through(part.x + share * float(i) / float(n), part.x + share * float(i + 1u) / float(n));
            if (!lightAt<kind, again, places>(k, tile, at, part.x + share * (float(i) + 0.5) / float(n), share / float(n), (all ? share : 1.0) / float(n), through, beside, starts, moved, place, sum)) hidden = true;
        }
    }
    if (over) cards.show(sum.all), sum.front = cards.front();
    return sum;
}
// The places of a pixel over which nothing moves.
StillPlaces stillPlaces(bool glass, uint tile, uint2 xy, bool over) {
    StillPlaces still = {};
    still.glass = glass, still.xy = xy, still.through = float2(1, 0), still.lit = CardsLit();
    if (!over) return still;
    const CardsOver cards = CardsOver(xy - g.p->margin);
    still.through = float2(cards.mean(), cards.through(0.0, 1.0).y);
    if (lined()) still.light = cards.light();
    still.lit = cards.lit, still.beside = cards.beside();
    return still;
}
AmongPlaces amongPlaces(uint tile, uint2 xy) {
    AmongPlaces still = {};
    still.of = samplesAmong(xy, tile), still.xy = xy;
    return still;
}
float4 frontOf<let kind : uint>(uint tile, uint2 xy) {
    if (lined() || !cardsLieOver<kind>(tile)) return float4(0);
    return CardsOver(xy - g.p->margin).front();
}
// The overlay over all of a pixel's exposure; false where another kernel makes the pixel: one that differs from step to step is csOver's.
bool overlayOver(uint2 xy, out OverlayRec ov) {
    const uint2 out = xy - g.p->margin;
    const uint width = g.p->size.x - 2u * g.p->margin;
    const uint4 raw = overlayAt(0u, out, width);
    ov = unpackOverlay(raw);
#ifndef BARE
    bool varies = false;
    for (uint k = 1; overlays() > 1u && k < kOverlays && !varies; ++k) varies = any(overlayOf(k, out, width) != raw);
    if (varies) {
        list(g.varied, xy);
        return false;
    }
#endif
    return true;
}
bool inPicture(uint2 xy) { return all(xy >= g.p->margin) && all(xy < g.p->size - g.p->margin); }
// A pixel's picture by one light for all of its places. Where they show another picture each, it is left to csPlaces.
void shade<let kind : uint, let again : bool>(uint tile, uint2 xy) {
    if (!inPicture(xy)) return;
    const uint2 out = xy - g.p->margin;
    OverlayRec ov;
    if (!overlayOver(xy, ov)) return;
    if (ov.a == 1.0) {  // nothing of the views is seen
        leave(out, srgbDecode(ov.o));
        return;
    }
    Exposure sum = unexposed();
    // The card walk has already applied each view's paint. Do not replace it by a stationary
    // sheet from the first view, or average changing card coverage independently of the paint.
    const bool timed = (g.kinds[tile] & kChanging) != 0u && (kind == AMONG_CARDS || cardsLieOver<kind>(tile));
    bool moved = kind == COVERED || timed || (kind == AMONG_CARDS && cardsMove(tile)), hidden = false;
    if (kind == COVERED) {
        const CardsOver cards = CardsOver(out);
        sum.all.ow.xyz = cards.light(), cards.show(sum.all);
    }
    else if (kind == ALONG || kind == ALONG_GLASS) {
        const float2 at = float2(xy) + 0.5, motion = oneMotion<kind == ALONG_GLASS ? 1u : 0u>(tile, at);
        moved = any(motion != 0.0);
        if (moved) lightAlong<kind == ALONG_GLASS>(g.views[0], at, motion, sum);
    } else if (kind == AMONG_CARDS) {
        MeanLight mean = {{float4(0), float4(0)}};
        hidden = (moved || (g.kinds[tile] & 0xffffu) != 0u) && !alongCards<again>(tile, xy, 1u, moved, mean);
        sum.all = mean.all;
    } else if (kind != AMONG_STILL && (g.kinds[tile] & 0xffffu) != 0u) {
        Starts starts;
        sum = exposed<kind, again, ONE_READ>(tile, xy, kPixel, 0u, kOverlays, starts, moved, hidden);
    }
    if (!again && hidden) {
        hide(xy);
        return;
    }
    LinesHere lines;
    // Asked for in one place of the kernel, whether something moves here or nothing.
    if (lined() && (moved || kind == AMONG_CARDS || kind == AMONG_STILL)) lines = linesHere(1.0, xy);
    if (!moved && (kind == AMONG_CARDS || kind == AMONG_STILL)) {
        AmongPlaces still = amongPlaces(tile, xy);
        still.lines = lines;
        leave(out, closeRun(still, 1.0, ov, meanOf(still, sampleShares(ov), 1.0)));
        return;
    }
    if (!moved) {
        StillPlaces still = stillPlaces(kind != PLAIN && kind != ALONG && kind != GENERAL, tile, xy, cardsLieOver<kind>(tile));
        still.begin();
        const Mean mean = meanOf(still, sampleShares(ov), 1.0);
        sum = unexposed();
        sum.all = mean.p;
        sum.front = frontOf<kind>(tile, xy);
        sum.missed = !nearEnough(mean, 1.0);
    }
    else {
        airOver(sum, 1.0, xy);
        if (lined()) linesOver(lines, sum, 1.0);
    }
    bool near;
    const float3 picture = onePicture(sum, 1.0, near);
    if (near) leave(out, underOverlay(picture, ov));
    else askPlaces(xy, moved);
}
// The same of a tile in which nothing moves, whose pixels at the scene's edges the group itself looks at again.
struct StillSquare : ISquare {
    uint2 origin;
    uint tile;
    bool over() { return cardsLieOver<STILL>(tile); }
    StillPlaces places(uint2 xy) {
        StillPlaces still = stillPlaces(true, tile, xy, over());
        still.begin();
        return still;
    }
    int pixel(uint2 at, out Parts light) {
        light = { float4(0), float4(0) };
        const uint2 xy = origin + at;
        OverlayRec ov;
        if (!inPicture(xy) || !overlayOver(xy, ov)) return DONE;
        if (ov.a == 1.0) {
            leave(xy - g.p->margin, srgbDecode(ov.o));
            return DONE;
        }
        const Mean mean = meanOf(places(xy), sampleShares(ov), 1.0);
        light = mean.p;
        return nearEnough(mean, 1.0) ? ONE : APART;
    }
    OverlayRec its(uint2 at) { return unpackOverlay(overlayAt(0u, origin + at - g.p->margin, g.p->size.x - 2u * g.p->margin)); }
    Parts place(uint2 at, uint j, out float share) { return shareOf(places(origin + at), j, sampleShares(its(at)), share); }
    float4 front(uint2 at) { return frontOf<STILL>(tile, origin + at); }
    void join(uint2 at, float3 picture) { leave(origin + at - g.p->margin, underOverlay(picture, its(at))); }
};
// A pixel whose overlay is another one at another step, or that both views hide at some moment. Where the overlay is another one at another step the light of a
// step's part of the shutter is under that step's own, and steps in a row that have the same one are one run, as a frame of
// plain steps has them (compose_common.slang). By one light for all places first, and by that alone what no view has: those are
// single pixels beside what goes past.
void shadeOver<let kind : uint, let again : bool, let places : uint>(uint tile, uint2 xy) {
    const uint2 out = xy - g.p->margin;
    const uint width = g.p->size.x - 2u * g.p->margin;
    float3 picture = float3(0);
    bool hidden = false, moved = kind == AMONG_CARDS && ((g.kinds[tile] & kChanging) != 0u || cardsMove(tile));
    if ((g.kinds[tile] & 0xffffu) != 0u || moved) {
        LightOfSteps each;
        if (kind == AMONG_CARDS) {
            [ForceUnroll] for (uint j = 0; j < kOverlays; ++j) each.at[j] = { float4(0), float4(0) };
            hidden = !alongCards<again>(tile, xy, kOverlays, moved, each);
        }
        [loop] for (uint by = 0u; by < (places == BOTH ? 2u : 1u); ++by) {
            bool near = true;
            Starts starts;
            uint end = 0u;
            picture = float3(0);
            for (uint first = 0; first < kOverlays; first = end) {
                const uint4 raw = overlayAt(first, out, width);
                for (end = first + 1u; end < kOverlays && all(overlayAt(end, out, width) == raw); ++end) {}
                const OverlayRec ov = unpackOverlay(raw);
                const float4 q = sampleShares(ov);
                const float m = end - first == kOverlays && kind != AMONG_CARDS ? 1.0 : float(end - first);
                linesDuring = float2(first, end) / float(kOverlays);
                float3 sums = float3(0);
                for (uint place = by != 0u ? 0u : kPixel; place < (by != 0u ? 4u : 5u); ++place) {
                    Exposure sum = unexposed();
                    if (kind == AMONG_CARDS) for (uint j = first; j < end; ++j) gather(sum.all, each.at[j]);
                    else sum = exposed<kind, again, places>(tile, xy, place, first, end, starts, moved, hidden);
                    airOver(sum, m, xy);
                    if (lined()) linesOver(linesHere(m, xy), sum, m);
                    bool is;
                    const float3 shown = onePicture(sum, m, is);
                    near = near && is;
                    sums += by != 0u ? q[place & 3u] * shown : shown;
                }
                picture += float(end - first) * (ov.a == 1.0 ? srgbDecode(ov.o) : underOverlay(sums, ov));
            }
            if (near || !moved) break;
        }
    }
    if (!again && hidden) {
        hide(xy);
        return;
    }
    if (!moved) {
        if (kind == AMONG_CARDS) {
            const AmongPlaces still = amongPlaces(tile, xy);
            picture = stillOver(still, out, width);
        } else picture = stillOver(stillPlaces(kind == GLASS, tile, xy, false), out, width);  // cards over it are csOverCards'
    }
    leave(out, picture / float(kOverlays));
}
// The sum over the steps where nothing moves.
float3 stillOver<P : IStill>(P still, uint2 out, uint width) {
    P those = still;
    float3 picture = float3(0);
    uint end = 0u;
    for (uint first = 0; first < kOverlays; first = end) {
        const uint4 raw = overlayAt(first, out, width);
        for (end = first + 1u; end < kOverlays && all(overlayAt(end, out, width) == raw); ++end) {}
        linesDuring = float2(first, end) / float(kOverlays);
        those.begin();
        const RunOf<P> sums = { those, end - first == kOverlays ? 1u : end - first };  // all of them: as a frame of one step
        const OverlayRec ov = unpackOverlay(raw);
        const float m = float(sums.steps);
#ifdef GIVEN
        firstShare = saturate((0.5 - linesDuring.x) / (linesDuring.y - linesDuring.x));
#endif
        picture += float(end - first) * closeRun(sums, m, ov, meanOf(sums, sampleShares(ov), m));
    }
    return picture;
}
#endif
#ifdef GIVEN
static const bool kAgain = true;  // the layer under the nearest surfaces is there already
#else
static const bool kAgain = false;
#endif
// `which`: the tiles' list (tile_class.slang's listOf).
void shadeTile<let kind : uint>(uint3 gid, uint3 lid, uint i) {
    const uint2 tile = tileOf(g.queue, g.which, gid.x);
#ifdef CODES
    left = float3(0);
    if (i == 0u) groupLate = 0u;
    GroupMemoryBarrierWithGroupSync();
#endif
#ifndef NO_LIGHT
    if (kind == STILL) {
        const StillSquare square = { tile * kTile, tile.y * g.p->tiles.x + tile.x };
        bySquare(square, lid.xy, i);
    } else
#endif
    shade<kind, kAgain>(tile.y * g.p->tiles.x + tile.x, tile * kTile + lid.xy);
#ifdef CODES
    GroupMemoryBarrierWithGroupSync();
#ifdef NO_LIGHT
    codes(tile, i);
#else
    if (kind == STILL || groupLate == 0u) {
        codes(tile, i);
        return;
    }
    // Into the picture, over which csPlaces draws the pixels that wait for it, and then csCodes takes the tile from there.
    const uint2 out = tile * kTile + lid.xy;
    if (inPicture(out)) g.picture[out - g.p->margin] = float4(left, 1);
    if (i == 0u) fileLate(tile);
#endif
#endif
}
#ifndef MOTION
#ifndef ONLY_CARDS
[shader("compute")]
[numthreads(16, 16, 1)]
void csStill(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { shadeTile<STILL>(gid, lid, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csAlong(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { shadeTile<ALONG>(gid, lid, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csAlongGlass(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { shadeTile<ALONG_GLASS>(gid, lid, i); }
#ifdef CODES
[shader("compute")]
[numthreads(16, 16, 1)]
void csCodes(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const uint2 tile = tileOf(g.queue, g.which, gid.x), out = tile * kTile - g.p->margin + lid.xy;
    if (all(out < g.p->size - 2u * g.p->margin)) leave(out, g.drawn.Load(int3(out, 0)).xyz);
    codes(tile, i);
}
#else
[shader("compute")]
[numthreads(16, 16, 1)]
void csGeneral(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { shadeTile<GENERAL>(gid, lid, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csGlass(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { shadeTile<GLASS>(gid, lid, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csPlain(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { shadeTile<PLAIN>(gid, lid, i); }
#endif
#endif
#ifndef BARE
void shadeListed<let kind : uint, let again : bool, let places : uint>(uint* from, uint i) {
    if (i >= from[3]) return;
    const uint word = from[kPixelHead + i];
    const uint2 xy = uint2(word & 0xffffu, word >> 16u);
    const uint tile = xy.y / kTile * g.p->tiles.x + xy.x / kTile;
#ifdef NO_LIGHT
    if (again) shade<kind, true>(tile, xy);
    else
#endif
    shadeOver<kind, again || kAgain, places>(tile, xy);
}
#ifdef NO_LIGHT
void shadePlaces<let kind : uint>(uint first, uint i) {}  // no pixel is left to it
#else
// The pixels of askPlaces, a thread for each place: with more than one of them it would hold more, and wait for the longest.
groupshared float3 placeShown[4u * kPlacesGroup];
groupshared uint placeHidden[kPlacesGroup];
void shadePlaces<let kind : uint>(uint first, uint i) {
    const uint mine = i >> 2u, n = first * kPlacesGroup + mine, j = i & 3u;
    const bool is = n < g.varied[kPlacesHead + 3u];
    const uint word = is ? g.varied[placeListed(n)] : 0u;
    const uint2 xy = uint2(word & (kNoneMoved - 1u), word >> 16u), out = xy - g.p->margin;
    const uint tile = xy.y / kTile * g.p->tiles.x + xy.x / kTile;
    if (j == 0u) placeHidden[mine] = 0u;
    GroupMemoryBarrierWithGroupSync();
    float3 shown = float3(0);
    OverlayRec ov;
    if (is) {
        ov = unpackOverlay(overlayAt(0u, out, g.p->size.x - 2u * g.p->margin));
        float share = sampleShares(ov)[j];
        Exposure own = unexposed();
        if ((word & kNoneMoved) != 0u) {
            StillPlaces still = stillPlaces(kind == GLASS, tile, xy, cardsLieOver<kind>(tile));
            still.begin();
            own.all = shareOf(still, j, sampleShares(ov), share);
            own.front = frontOf<kind>(tile, xy);
        } else if (share > 0.0) {
            Starts starts;
            bool moved = false, hidden = false;
            own = exposed<kind, kAgain, PLACES>(tile, xy, j, 0u, kOverlays, starts, moved, hidden);
            airOver(own, 1.0, xy);
            if (!kAgain && hidden) InterlockedOr(placeHidden[mine], 1u);
            if (lined()) linesOver(linesHere(1.0, xy), own.all, own.front, 1.0);
        }
        if (share > 0.0) shown = share * placePicture(own.all, 1.0, own.front);
    }
    placeShown[i] = shown;
    GroupMemoryBarrierWithGroupSync();
    if (!is || j != 0u) return;
    if (placeHidden[mine] != 0u) hide(xy);
    else leave(out, underOverlay(((placeShown[i] + placeShown[i + 1u]) + placeShown[i + 2u]) + placeShown[i + 3u], ov));
}
#endif
#ifndef GIVEN
#ifndef ONLY_CARDS
[shader("compute")]
[numthreads(256, 1, 1)]
void csHidden(uint3 id : SV_DispatchThreadID) { shadeListed<GENERAL, true, ONE_READ>(g.counts, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csHiddenGlass(uint3 id : SV_DispatchThreadID) { shadeListed<GLASS, true, ONE_READ>(g.counts, id.x); }
#endif
[shader("compute")]
[numthreads(256, 1, 1)]
void csHiddenCards(uint3 id : SV_DispatchThreadID) { shadeListed<AMONG_CARDS, true, ONE_READ>(g.counts, id.x); }
#endif
#ifdef LIT_CARDS
[shader("compute")]
[numthreads(16, 16, 1)]
void csCardLightLit(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { cardsOverTile(cardsOf(), cardsOf()->tiles[tileCount() + 4u + gid.x], g.p->tiles.x, g.p->margin, lid.xy); }
#endif
#ifndef NO_CARDS
[shader("compute")]
[numthreads(16, 16, 1)]
void csCovered(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { shadeTile<COVERED>(gid, lid, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csAmong(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { shadeTile<AMONG_CARDS>(gid, lid, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csAmongStill(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { shadeTile<AMONG_STILL>(gid, lid, i); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csOverCards(uint3 id : SV_DispatchThreadID) { shadeListed<AMONG_CARDS, false, BOTH>(g.varied, id.x); }
#endif
#ifndef ONLY_CARDS
[shader("compute")]
[numthreads(256, 1, 1)]
void csOver(uint3 id : SV_DispatchThreadID) { shadeListed<GENERAL, false, BOTH>(g.varied, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csOverGlass(uint3 id : SV_DispatchThreadID) { shadeListed<GLASS, false, BOTH>(g.varied, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csPlaces(uint3 gid : SV_GroupID, uint i : SV_GroupIndex) { shadePlaces<GENERAL>(gid.x, i); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csPlacesGlass(uint3 gid : SV_GroupID, uint i : SV_GroupIndex) { shadePlaces<GLASS>(gid.x, i); }
#endif
#endif
#else  // MOTION

// The pixels of a tile with several motions, as csGeneral will look them up, but without their light: place() marks the
// tiles that it wants the layer under the nearest surfaces in. Under an overlay for each step also at those instants.
void search(uint k, uint tile, float2 at, uint2 xy, uint n, float from, float share) {
    Starts starts = startsOf<GENERAL>(k, tile, xy);
    for (uint i = 0; i < n; ++i) {
        uint of;
        place<0, false>(k, tile, at, from + share * (float(i) + 0.5) / float(n), starts.own, starts.solid, starts.here, of);
    }
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csSearch(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    const uint2 place = tileOf(g.queue, g.which, gid.x), xy = place * kTile + lid.xy;
    const uint tile = place.y * g.p->tiles.x + place.x;
    if (any(xy < g.p->margin) || any(xy >= g.p->size - g.p->margin)) return;
    const float2 at = float2(xy) + 0.5;
    for (uint k = 0; k < 2u; ++k) {
        const uint n = instants(k, tile), half = overlays() > 1u ? kOverlays / 2u : 0u;
        search(k, tile, at, xy, n, 0.5 * float(k), 0.5);
        if (half != 0u && n % half != 0u) search(k, tile, at, xy, (n + half - 1u) / half * half, 0.5 * float(k), 0.5);
    }
}
// Those tiles, in ascending order: how many are in each 1024, then each one's place.
groupshared uint sharedCount, sharedBits[32];
static const uint kSum = 1024u;
[shader("compute")]
[numthreads(256, 1, 1)]
void csCount(uint3 gid : SV_GroupID, uint i : SV_GroupIndex) {
    if (i == 0u) sharedCount = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint n = 0;
    for (uint j = 0; j < 4u; ++j) {
        const uint tile = gid.x * kSum + 4u * i + j;
        if (tile < tileCount()) n += g.kinds[tile] >> 31u;
    }
    if (n != 0u) InterlockedAdd(sharedCount, n);
    GroupMemoryBarrierWithGroupSync();
    if (i == 0u) g.counts[gid.x] = sharedCount;
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csOpen(uint3 gid : SV_GroupID, uint i : SV_GroupIndex) {
    if (i < 32u) sharedBits[i] = 0u;
    if (i == 0u) {
        uint before = 0, all = 0;
        for (uint k = 0; k < (tileCount() + kSum - 1u) / kSum; ++k) {
            if (k == gid.x) before = all;
            all += g.counts[k];
        }
        sharedCount = before;
        if (gid.x == 0u) {
            const uint head[8] = {6u, all, 0u, 0u, all, 1u, 1u, 0u};
            for (uint k = 0; k < 8u; ++k) g.given[k] = head[k];
        }
    }
    GroupMemoryBarrierWithGroupSync();
    uint mine = 0;
    for (uint j = 0; j < 4u; ++j) {
        const uint tile = gid.x * kSum + 4u * i + j;
        if (tile < tileCount()) mine |= (g.kinds[tile] >> 31u) << j;
    }
    if (mine != 0u) InterlockedOr(sharedBits[i / 8u], mine << (4u * (i % 8u)));
    GroupMemoryBarrierWithGroupSync();
    if (mine == 0u) return;
    uint at = sharedCount + countbits(sharedBits[i / 8u] & ((1u << (4u * (i % 8u))) - 1u));
    for (uint k = 0; k < i / 8u; ++k) at += countbits(sharedBits[k]);
    for (uint j = 0; j < 4u; ++j) {
        if ((mine >> j & 1u) == 0u) continue;
        const uint tile = gid.x * kSum + 4u * i + j;
        g.given[kOpenHead + at++] = tile % g.p->tiles.x | tile / g.p->tiles.x << 16u;
    }
}
#endif
#elif defined(AIR_OVER)
#include "air_over.slang"
#else  // SOLIDS
#include "solids.slang"
#endif
