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
// GIVEN: the views are products of other nodes (view3d/shutter.h's engine.shutter.lookup): their light in the stored view's
// form, and each pixel's surfaces, from which their motion and nearness come. MOTION: the part that needs no light.
//
// CODES, 8 or 10: a frame that nobody reads but an encoder ends in its samples of so many bits, and not in a picture first
// (engine.out.surface's linear plane, shaders/loop). The tiles that one read at a time answers and no overlay touches are
// written so by csStill, csAlong and csAlongGlass, all others by csCodes from the picture that their kernels stored. The
// samples are the same either way, but for a code here and there where a driver rounds one kernel's last places otherwise.
#ifdef MOTION
#define GIVEN
#endif
#ifdef CODES
#define BARE
#endif
#include "compose_step.slang"
#include "../common/palladion/msaa.slang"
#include "shutter_push.slang"
#include "tile_class.slang"
#include "../common/palladion/tile_list.slang"
#include "../view3d/glass_samples.slang"
#ifdef CODES
#include "../loop/output_codes.slang"
#include "../loop/row_cells.slang"
struct Coding {  // after Params
    VideoRows rows;
    uint2 extent;
    uint stride;  // words from a row to the next
    uint pad;
};
#endif
#include "../view3d/moment_cards.slang"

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
    DescriptorHandle<Texture2D<float2>> near0;    // the depth as draw_code.slang keeps it, and the draw's code (view3d/draw_code.slang)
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
struct LookupPush {
    float* tables;
    Params* p;
    ViewRef* views;
    uint* counts;   // the hidden pixels (list()); csCount's sums
#ifdef CODES
    uint2* cells;   // of 16 x 16 (row_cells.slang)
#else
    uint* over;     // a tiled overlay's tiles (overlay_record.slang)
#endif
    uint* given;    // the tiles where what lies under the nearest surfaces is drawn: a draw's four words, a dispatch's, the tiles (x | y << 16)
    List* lists;    // [layer][view][near, far][tile]
    uint* kinds;    // [tile]
#ifdef CODES
    uint* bytes;    // the output's
#else
    uint4* overlay; // the shutter's one overlay, or null; with several, `overlays`
#endif
    uint* queue;    // the tiles by what draws them: tile_list.slang's
    uint flags;
    uint which;     // the list (listOf)
    OverlayRef* overlays;
    uint* varied;   // the pixels where the steps' overlays differ, as the hidden ones are listed
#ifdef CODES
    DescriptorHandle<Texture2D<float4>> picture;  // csCodes'
#else
    DescriptorHandle<RWTexture2D<float4>> picture;
#endif
};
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

struct OverlayPush { OverlayRef* to; uint4* pixels; uint4* tiles; };
[[vk::push_constant]] ConstantBuffer<OverlayPush> put;
[shader("compute")]
[numthreads(1, 1, 1)]
void csOverlays() {
    put.to->pixels = put.pixels;
    put.to->tiles = put.tiles;
}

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
};
CardsRef* cardsRef() { return (CardsRef*)((uint4*)((OverlayRef*)(g.views + 3) + kOverlays) + 1); }  // behind the Filter
Cards* cardsOf() { return cardsRef()->cards; }

uint tileCount() { return g.p->tiles.x * g.p->tiles.y; }
uint slotOf(uint view, uint layer, uint whole, uint tile) { return ((layer * 2u + view) * 2u + whole) * tileCount() + tile; }

#ifndef GIVEN
// ---- the cards' part of a tile
// The ranks (moment_cards.slang) of all that a tile's reads can meet in the views, the least and the most of them.
uint2 ranksAbout(Cards* cards, uint tile, bool see) {
    const uint2 tiles = g.p->tiles;
    const float2 at = float2(tile % tiles.x, tile / tiles.x);
    uint2 all_ = uint2(kRankMask, 0u);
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
                            uint span = cards->count | cards->count << 16u;  // of what was not drawn
                            if (view == 0u || (g.kinds[t] & kSecond) != 0u) span = cards->spans[view * tileCount() + t];
                            all_ = uint2(min(all_.x, span & 0xffffu), max(all_.y, span >> 16u));
                        }
                }
            }
        }
    }
    return all_;
}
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
    const uint2 ranks = ranksAbout(cards, tile, (g.kinds[tile] & kSees) != 0u);
    // The first card that hides the tile, and how far those before it go within the shutter.
    const float2 mid = 0.5 * float2(lo + hi) - 0.5;
    uint until = ranks.y, last = ~0u;
    float farthest = 0.0;
    bool hides = false;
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
            last = k;
            MomentCard* card = cards->of + k;
            // As far as it would at the fastest that it goes: it may turn back.
            for (uint j = 0; j + 1u < kMoments; ++j) {
                const float4 a = card->turn[j], z = card->turn[j + 1u];
                const float2 d = (z.xy - a.xy) * mid.x + (z.zw - a.zw) * mid.y + card->from[j + 1u] - card->from[j];
                farthest = max(farthest, length(d) / length(a.xy) * float(kMoments));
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
    const uint n = least == 1u ? 1u : 2u << firstbithigh(least - 1u);
    const CardTile kind = last >= ranks.x ? CardTile::AMONG : hides ? CardTile::COVER : CardTile::OVER;
    cards->tiles[tile] = CardWord(kind, n, farthest < kStill, last + 1u).word;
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
static const uint UNDER = 8u, kOpenHead = 8u, kHiddenHead = 4u;
void open(int2 at) {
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
    uint n;  // a dispatch's three words, how many, then the pixels
    InterlockedAdd(to[3], 1u, n);
    if (n % 256u == 0u) InterlockedAdd(to[0], 1u);
    to[1] = 1u;
    to[2] = 1u;
    to[kHiddenHead + n] = xy.y << 16u | xy.x;
}
void hide(uint2 xy) { list(g.counts, xy); }  // where the counts were

// ---------------------------------------------------------------- the lookup
// With ONE_LIGHT defined (shutter_one.slang) no surface is display-referred: `ow` holds a pixel's radiance and the coverage of what has it, `s` is not
// bound, and the rest of the pixel is background.
#ifdef ONE_LIGHT
static const bool kTwoLights = false;
#else
static const bool kTwoLights = true;
#endif
#ifdef BARE
static const bool kBare = true;  // for tiles that no overlay has anything in
#else
static const bool kBare = false;
#endif
bool oneLight() { return !kTwoLights; }
void apart(inout float4 ow, inout float3 s) {
    if (!oneLight()) return;
    s = ow.xyz;
    ow.xyz = (1.0 - ow.w) * float3(g.tables[0], g.tables[1], g.tables[2]);
}
#ifdef GIVEN
// A given view's nearness, where a transparent layer is compared with it as that keeps its own (view3d/draw_code.slang).
static const uint KEPT = 64u;
float solidNear(ViewRef r, int3 p) {
    const uint2 v = r.near0.Load(p);
    if (v.y == 0u) return -1.0;
    const float near = asfloat(v.x);
    if ((g.flags & KEPT) == 0u) return near;
    const float2 depth = r.index == 0u ? g.p->depth.xy : g.p->depth.zw;
    const float range = g.p->range[r.index];
    return roundHalf(range > 0.0 ? 1.0 / (1.0 + (1.0 - depth.x - depth.y / near) * range) : depth.x + depth.y * near);
}
float4 storedLight(ViewRef r, int3 p) { return oneLight() ? r.s.Load(p) : r.ow.Load(p); }
#else
float solidNear(ViewRef r, int3 p) { return r.near0.Load(p).x; }
float4 storedLight(ViewRef r, int3 p) { return r.ow.Load(p); }
#endif
int3 clamped(float2 at) { return int3(clamp(int2(floor(at)), int2(0), int2(g.p->size) - 1), 0); }

// The transparent layer's where it has something, else the solid surface's.
float2 motionAt<let layer : uint>(ViewRef r, float2 at) {
    const int3 p = clamped(at);
    return layer == 1u && r.near1.Load(p).x > 0.0 ? r.motion1.Load(p) : r.motion0.Load(p);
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
    const float near = r.near1.Load(p).x;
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
float weight(Cubic q, uint j) { return q.x[j & 3u] * q.y[j >> 2u]; }
// The sum of such a read, kept between the least and the most of the four pixels about the place: beside something very
// bright the cubic would leave a dark line. `both`: there is an `s` to add.
struct Read { float4 c, low, high; float3 d, lowS, highS; };
Read reading() { return {float4(0), float4(1e30), float4(-1e30), float3(0), float3(1e30), float3(-1e30)}; }
bool innermost(uint j) { return j == 5u || j == 6u || j == 9u || j == 10u; }  // of a cubic read's pixels, the four about the place
void add<let both : bool>(inout Read r, float w, bool about, float4 c, float3 d) {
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
        c = oneLight() ? r.wholeS.Load(on) : r.wholeOw.Load(on);
        if (!oneLight()) d = r.wholeS.Load(on).xyz;
#else
        c = r.sharpOw.Load(on);
        if (!oneLight()) d = r.sharpS.Load(on).xyz;
#endif
        return;
    }
    c = storedLight(r, on);
    if (!oneLight()) d = r.s.Load(on).xyz;
}
// Whether the transparent layer has something at a pixel, the edge of something solid before it too.
#ifdef GIVEN
bool listed(ViewRef r, uint2 xy) { return r.layered != 0u && r.near1.Load(int3(xy, 0)).y != 0.0; }
#else
bool listed(ViewRef r, uint2 xy) { return (g.p->flags & LAYERED) != 0u && r.near1.Load(int3(xy, 0)).y != 0.0; }
#endif
void lightOf<let glass : bool>(ViewRef r, float2 at, out float4 c, out float3 d) {
    const Cubic q = cubicAt(at);
    Read sum = reading();
    for (uint j = 0; j < 16u; ++j) {
        const int3 on = texel(q, j);
        float4 a;
        float3 b;
        pixelOf(r, on, glass && listed(r, uint2(on.xy)), a, b);
        add<kTwoLights>(sum, weight(q, j), innermost(j), a, b);
    }
    close<kTwoLights>(sum, c, d);
}
// A way through a view's light. Its mean along that line is a fixed weight for each texel about it: along the line's longer
// side a column of texels has exactly the weight that the cubic filter has when it goes along the line; across, the column is
// read between two texels, where the line passes it. A way that shrinks goes over into the pixel itself, so nothing changes
// over between a short one and none. A clamp as with close().
float integral(float x) {  // the cubic filter's, from 0 to x
    const float a = min(abs(x), 2.0);
    const float r = a < 1.0 ? a * (1.0 + a * a * (0.375 * a - 0.8333333)) : -0.16666667 + a * (2.0 + a * (-2.0 + a * (0.8333333 - 0.125 * a)));
    return x < 0.0 ? -r : r;
}
static const int kColumns = 512;  // kFarthest's, and what the filter has past both ends
struct Way {
    bool steep;  // its columns are rows
    float low, high, row, slope;
    int first, last;
    __init(float2 from, float2 to) {
        float2 a = from - 0.5, b = to - 0.5;
        steep = abs(b.y - a.y) > abs(b.x - a.x);
        if (steep) { a = a.yx; b = b.yx; }
        if (a.x > b.x) { const float2 c = a; a = b; b = c; }
        const float way = b.x - a.x, least = 1.0 / 64.0, more = max(least - way, 0.0) * 0.5;
        slope = way > least ? (b.y - a.y) / way : 0.0;
        low = a.x - more, high = b.x + more, row = way > least ? a.y : 0.5 * (a.y + b.y);
        first = int(floor(low)) - 1, last = min(int(floor(high)) + 2, first + kColumns - 1);
    }
    float weight(int column) { return (integral(high - float(column)) - integral(low - float(column))) / (high - low); }
    float across(int column) { return row + slope * (clamp(float(column), low, high) - low); }
    // Its texels one by one, two a column, and their weights.
    uint texels() { return 2u * uint(last - first + 1); }
    int3 texel(uint j, out float w) {
        const int column = first + int(j >> 1u);
        const float place = across(column), below = floor(place);
        const int2 to = int2(column, int(below) + int(j & 1u));
        w = weight(column) * ((j & 1u) != 0u ? place - below : 1.0 - (place - below));
        return int3(clamp(steep ? to.yx : to, int2(0), int2(g.p->size) - 1), 0);
    }
};
struct Filter { DescriptorHandle<SamplerState> between; };  // after the overlays' records
// A view's light along such a way. `whole`: the finished picture, what is transparent with it, which is stored where such a tile
// reads (motion.slang's csFinish, csFinishGiven).
void lightAlong<let whole : bool>(ViewRef r, float2 from, float2 to, out float4 ow, out float3 s) {
    const Way way = Way(from, to);
    const DescriptorHandle<SamplerState> between = ((Filter*)(g.overlays + kOverlays))->between;
    uint2 room;
    r.s.GetDimensions(room.x, room.y);
#ifndef GIVEN
    r.ow.GetDimensions(room.x, room.y);
#endif
    const float2 texel = 1.0 / float2(room), edge = float2(g.p->size - 1u);  // the textures may have more than the view, which nobody wrote
    Read sum = reading();
    for (int k = way.first; k <= way.last; ++k) {
        const float w = way.weight(k), place = way.across(k);
        const float2 on = (clamp(way.steep ? float2(place, float(k)) : float2(float(k), place), float2(0.0), edge) + 0.5) * texel;
#ifdef GIVEN
        float4 c;
        if (oneLight()) c = whole ? r.sharpS.SampleLevel(between, on, 0.0) : r.s.SampleLevel(between, on, 0.0);
        else c = whole ? r.sharpOw.SampleLevel(between, on, 0.0) : r.ow.SampleLevel(between, on, 0.0);
#else
        const float4 c = whole ? r.sharpOw.SampleLevel(between, on, 0.0) : r.ow.SampleLevel(between, on, 0.0);
#endif
        sum.c += w * c;
        sum.low = min(sum.low, c);
        sum.high = max(sum.high, c);
        if (oneLight()) continue;
        const float3 d = whole ? r.sharpS.SampleLevel(between, on, 0.0).xyz : r.s.SampleLevel(between, on, 0.0).xyz;
        sum.d += w * d;
        sum.lowS = min(sum.lowS, d);
        sum.highS = max(sum.highS, d);
    }
    close<kTwoLights>(sum, ow, s);
}
// A view's solid light at a place within a moment, where what is seen there goes on by `way`: along all of that way, so that the
// moments' ways follow on each other. Read at the middle alone, a line narrower than the way from one moment to the next leaves
// a comb. A short way is read as one place, by the cubic both ways: up to a px and a half that is as near the exact picture and
// costs half as much.
static const float kShortWay = 1.5;
bool longWay(float2 way) { return dot(way, way) > kShortWay * kShortWay; }
void lightWithin(ViewRef r, float2 at, float2 way, out float4 c, out float3 d) {
    if (longWay(way)) lightAlong<false>(r, at - 0.5 * way, at + 0.5 * way, c, d);
    else lightOf<false>(r, at, c, d);
}
// Whether a texel shows what goes by `motion`.
bool goesBy(ViewRef r, int3 on, float2 motion) { return between(r.motion0.Load(on), motion) <= g.p->tolerance; }
// Whether all of such a way about `at` does, as the texels tell that lie a pixel or so from each other on it.
bool allGoesBy(ViewRef r, float2 at, float2 way, float2 motion) {
    const uint n = dot(way, way) > 9.0 ? 2u : 1u;
    for (uint i = 1u; i <= n; ++i) {
        const float2 off = way * (0.5 * float(i) / float(n));
        if (!goesBy(r, clamped(at - off), motion) || !goesBy(r, clamped(at + off), motion)) return false;
    }
    return true;
}
// Of the texels along such a way at a thing's edge, those that count for what goes by `motion` and is as near as `near`.
//   All: each of them.
//   Unhidden: not those of something nearer, which goes another way and is seen at other moments. The rest stand for them.
//   Nearer by more than one object's own depth, here and in passes(): what lies close to a wall and nearly goes with it counts as
//   one motion with it in the tile's list, so nothing else would bring its light.
//   Itself: its own alone, and no more light than their share: what else is there is another read's.
enum Take { All, Unhidden, Itself };
struct Taken {
    Take take;
    float2 motion;
    float near;
    bool has(ViewRef r, int3 on) {
        if (take == Take.All || goesBy(r, on, motion)) return true;
        return take == Take.Unhidden && !behind(near, solidNear(r, on));
    }
};
// The sum over them, whose weights come to `all_`, as light, and the share of the way that it is of.
float close<let both : bool>(Read sum, Taken taken, float all_, out float4 c, out float3 d) {
    if (taken.take == Take.All || all_ < 0.125) {
        close<both>(sum, c, d);
        return 1.0;
    }
    sum.c /= all_, sum.d /= all_;
    close<both>(sum, c, d);
    return min(all_, 1.0);
}
float lightOnly(ViewRef r, float2 at, float2 goes, Taken taken, out float4 c, out float3 d) {
    const Way way = Way(at - 0.5 * goes, at + 0.5 * goes);
    Read sum = reading();
    float all_ = 0.0;
    const uint reads = way.texels();
    for (uint j = 0; j < reads; ++j) {
        float w;
        const int3 on = way.texel(j, w);
        if (w == 0.0 || !taken.has(r, on)) continue;
        float4 a;
        float3 b;
        pixelOf(r, on, false, a, b);
        add<kTwoLights>(sum, w, true, a, b);
        all_ += w;
    }
    if (all_ >= 0.125) return close<kTwoLights>(sum, taken, all_, c, d);
    c = float4(0), d = float3(0);
    if (taken.take == Take.Itself) return 0.0;
    lightOf<false>(r, at, c, d);
    return 1.0;
}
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
    float2 seen[kMost];
    uint have = 0;
    for (uint m = 0; m < n; ++m) {
        const float2 start = own.v[m];
        float2 q = at - f * start, lastPlace = float2(0), lastMotion = float2(0);
        for (uint i = 0; i < 4u; ++i) {
            bool known = false;
            for (uint j = 0; j < have; ++j) known = known || all(abs(seen[j] - q) < 0.75);
            if (known) break;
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
                seen[have++] = p;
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
                const float2 q = at - f * hit.motion, before = r.near1.Load(clamped(q));
                if (solidNear(r, clamped(q)) < hit.near && (before.x <= 0.0 || behind(before.x, hit.near))) hit.near = kNone;
            }
            return hit;
        }
    }
    hit.at = at - f * here;
    if (layer == 1u && r.near1.Load(clamped(at)).x <= 0.0) {
        // `here` is of something solid. If that is before the transparent surface that lies beside it, it hides the surface
        // here in both views; if not, no transparent surface is known of.
        hit.near = r.near1.Load(clamped(hit.at)).x;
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

// Whether some transparent surface is display-referred, and whether nothing at all is, so that sharpOw holds radiance and
// the coverage of what has it.
static const uint DISPLAY_GLASS = 16u, SHARP_ONE = 32u;

// How many overlays the shutter has: with several, one for each step.
uint overlays() { return g.flags >> 16u; }
// The one at a moment.
uint4 overlayOf(uint moment, uint2 out, uint width) {
    const OverlayRef r = g.overlays[moment * overlays() / kOverlays];
    return r.pixels == nullptr ? uint4(0u) : overlayRecord(r.pixels, r.tiles, out, width);
}

#ifdef GIVEN
// What stands still, as a frame of one step has it: the mean of the two views, which show the same but where a shadow moves
// over it.
View storedOf(ViewRef r) { return {r.samples, r.records, 1u, r.ow, r.s, r.edge}; }
View wholeOf(ViewRef r) { return {r.wholeSamples, r.wholeRecords, 1u, r.wholeOw, r.wholeS, r.wholeEdge}; }
// Where the second view was not drawn (csNeed), the first one's.
uint viewsAt(uint2 xy) { return (g.kinds[xy.y / kTile * g.p->tiles.x + xy.x / kTile] & (kOne | kHeld)) != 0u ? 1u : 2u; }
struct Samples { float4 ow[4]; float3 s[4]; };
void addSamples(inout Samples to, View v, uint2 xy, float share) {
    const uint edge = v.edge.Load(int3(xy, 0));
    const bool stored = edge - 1u < v.records;
    float4 ow = float4(0);
    float3 s = float3(0);
    if (!stored) { ow = v.ow.Load(int3(xy, 0)); s = v.s.Load(int3(xy, 0)).xyz; }
    for (uint j = 0; j < 4u; ++j) {
        if (stored) {
            const uint4 w = v.samples[(edge - 1u) * 4u + j];
            ow = float4(unpackHalf2(w.x), unpackHalf2(w.y));
            s = float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
        }
        to.ow[j] += share * ow;
        to.s[j] += share * s;
    }
}
Samples samplesOf<let glass : bool>(uint2 xy) {
    Samples to;
    for (uint j = 0; j < 4u; ++j) { to.ow[j] = float4(0); to.s[j] = float3(0); }
    const uint views = viewsAt(xy);
    [loop] for (uint k = 0; k < views; ++k) {
        const ViewRef r = g.views[k];
        if (glass && listed(r, xy)) addSamples(to, wholeOf(r), xy, 1.0 / float(views));
        else addSamples(to, storedOf(r), xy, 1.0 / float(views));
    }
    return to;
}
#else
// The first view's own pixel at each of its samples, as a frame of one step has it.
struct Samples { float4 ow[4]; float3 s[4]; };
// What glass_pixel.slang stores of a pixel or a sample.
void storedPixel(float4 a, float3 b, out float4 ow, out float3 s) {
    ow = a;
    s = b;
    if ((g.flags & SHARP_ONE) == 0u) return;
    s = ow.xyz;
    ow.xyz = (1.0 - ow.w) * float3(g.tables[0], g.tables[1], g.tables[2]);
}
void storedPixel(ViewRef r, uint2 xy, out float4 ow, out float3 s) {
    float3 b = float3(0);
    if ((g.flags & SHARP_ONE) == 0u) b = r.sharpS.Load(int3(xy, 0)).xyz;
    storedPixel(r.sharpOw.Load(int3(xy, 0)), b, ow, s);
}
Samples samplesOf<let glass : bool>(uint2 xy) {
    const ViewRef r = g.views[0];
    const bool whole = glass && listed(r, xy);
    float4 ow = float4(0);
    float3 s = float3(0);
    uint4 own[4];
    const bool apart = whole && getSamples(r.samples, g.p->size, xy, own);
    if (whole) storedPixel(r, xy, ow, s);
    Samples to;
    for (uint j = 0; j < 4u; ++j) {
        if (apart) storedPixel(float4(unpackHalf2(own[j].x), unpackHalf2(own[j].y)), float3(unpackHalf2(own[j].z), unpackHalf2(own[j].w).x), to.ow[j], to.s[j]);
        else if (whole) {
            to.ow[j] = ow;
            to.s[j] = s;
        } else {
            const float4 c = loadMS(r.raster, int2(xy), int(j));
            to.ow[j] = c.w > 0.0 ? float4(0, 0, 0, 1) : float4(c.xyz, 0);
            to.s[j] = c.w > 0.0 ? c.xyz : float3(0);
        }
    }
    return to;
}
#endif
// What an overlay lets through of them, as compose_step.slang's contribution has it.
void under(Samples c, OverlayRec ov, out float4 ow, out float3 s) {
    const float4 q = sampleShares(ov);
    ow = float4(0);
    s = float3(0);
    for (uint j = 0; j < 4u; ++j) {
        ow += q[j] * c.ow[j];
        s += q[j] * c.s[j];
    }
}
#ifdef GIVEN
void sharp<let glass : bool>(uint2 xy, OverlayRec ov, out float4 ow, out float3 s) {
    ow = float4(0);
    s = float3(0);
    const uint views = viewsAt(xy);
    [loop] for (uint k = 0; k < views; ++k) {
        float4 a;
        float3 b;
        const ViewRef r = g.views[k];
        if (glass && listed(r, xy)) contribution(wholeOf(r), xy, ov, a, b);
        else contribution(storedOf(r), xy, ov, a, b);
        ow += a / float(views);
        s += b / float(views);
    }
}
#else
void sharp<let glass : bool>(uint2 xy, OverlayRec ov, out float4 ow, out float3 s) {
    const ViewRef r = g.views[0];
    const bool whole = glass && listed(r, xy);
    // A stored pixel is the mean of its samples (with one overlay for all steps, one with something transparent has that one's
    // shares already). They are asked for one by one only where an overlay lets more through at one than at another.
    if (!kBare && !(whole && overlays() < 2u) && any(sampleShares(ov) != 0.25)) under(samplesOf<glass>(xy), ov, ow, s);
    else if (whole) storedPixel(r, xy, ow, s);
    else {
        ow = r.ow.Load(int3(xy, 0));
        s = float3(0);
        if (oneLight()) apart(ow, s);
        else s = r.s.Load(int3(xy, 0)).xyz;
    }
}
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
// The transparent layer's light at a place, and what it takes of the light behind it.
struct Layer { float4 ow; float3 s; float through; };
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
// One texel of such a read.
void texelUnder(ViewRef r, int3 on, Over over, Layer layer, float near, out float4 a, out float3 b) {
    bool whole = over == Over.Whole && listed(r, uint2(on.xy));
#ifdef GIVEN
    whole = whole || (r.layered != 0u && r.near1.Load(on).x == kNone);
#endif
    pixelOf(r, on, whole, a, b);
    apart(a, b);
    bool covered = over == Over.Found && solidNear(r, on) <= near;
    if (over == Over.Own) {
        const float its = r.near1.Load(on).x;
        covered = its > 0.0 && its < near;
        if (covered) {
            float4 display = float4(0);
            if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(on);
            layer = layerOf(r.glass.Load(on), display);
        }
    }
    if (!covered) return;
    a = layer.through * a + layer.ow;
    b = layer.through * b + layer.s;
}
// `goes`: the way that what is seen there goes within the moment, as lightWithin() has it. The texels are asked one by one
// along it, two a column: what lies over each is its own. The share of the way that it is of, as lightOnly().
float lightUnder(ViewRef r, float2 at, float2 goes, Taken taken, Over over, Layer layer, float near, out float4 c, out float3 d) {
    const Cubic q = cubicAt(at);
    if (over == Over.Own)
        for (uint j = 0; j < 4u; ++j) near = max(near, solidNear(r, texel(q, 5u + (j & 1u) + 4u * (j >> 1u))));
    const bool along = longWay(goes);
    const Way way = Way(at - 0.5 * goes, at + 0.5 * goes);
    const uint reads = along ? way.texels() : 16u;
    float all_ = 0.0;
    Read sum = reading();
    for (uint j = 0; j < reads; ++j) {
        int3 on;
        float w;
        if (along) on = way.texel(j, w);
        else on = texel(q, j), w = weight(q, j);
        // The one in the middle is what was found.
        if (w == 0.0 || (!(taken.take == Take.Unhidden && all(on.xy == int2(floor(at)))) && !taken.has(r, on))) continue;
        all_ += w;
        float4 a;
        float3 b;
        texelUnder(r, on, over, layer, near, a, b);
        add<true>(sum, w, along || innermost(j), a, b);
    }
    if (all_ >= 0.125) return close<true>(sum, taken, all_, c, d);
    c = float4(0), d = float3(0);
    if (taken.take == Take.Itself) return 0.0;
    texelUnder(r, clamped(at), over, layer, near, c, d);  // too little of the way counts, which leaves the middle
    return 1.0;
}
#if defined(GIVEN) || defined(BARE)  // such a frame's cards are all in its views; and no tile that has some is bare
static const bool kCards = false;
Samples samplesAmong(uint2 xy, uint tile) { return samplesOf<false>(xy); }
#else
static const bool kCards = true;
// ---- cards that something of the views may lie before
// What the cards up to a rank show, and what they let through: at up to four ranks. Of a fifth, as at the next one before.
struct CardsTo {
    uint4 rank;  // ~0: none
    float4 of[4];
    __init() { rank = uint4(~0u); [ForceUnroll] for (uint i = 0; i < 4u; ++i) of[i] = float4(0, 0, 0, 1); }
    [mutating] void ask(uint r) {
        if (any(rank == r)) return;
        const bool4 free = rank == ~0u;
        rank = select(bool4(free.x, free.y && !free.x, free.z && !free.y, free.w && !free.z), uint4(r), rank);
    }
    float4 upTo(uint r) {
        const uint4 key = select(rank <= r, rank + 1u, uint4(0u));
        const uint nearest = max(max(key.x, key.y), max(key.z, key.w));
        const float4 found = nearest == key.x ? of[0] : nearest == key.y ? of[1] : nearest == key.z ? of[2] : of[3];
        return nearest == 0u ? float4(0, 0, 0, 1) : found;
    }
    [mutating] void walk(uint2 xy, uint tile, float t) {
        Cards* cards = cardsOf();
        const CardWord word = CardWord(cards->tiles[tile]);
        float4 sum = float4(0, 0, 0, 1);
        bool4 open = rank != ~0u;
        CardBits bits = CardBits(cards, xy - g.p->margin);
        while (any(open) && word.word != 0u && sum.w > 1.0 / 1024.0 && bits.more()) {
            const uint k = bits.next();
            if (k >= word.until()) break;
            const bool4 here = open & (rank <= k);
            [ForceUnroll] for (uint i = 0; i < 4u; ++i) of[i] = here[i] ? sum : of[i];
            open = open & !here;
            if (!any(open)) break;
            CardReader card = CardReader(cards, k);
            const float4 v = card.time(cards, xy - g.p->margin, t, word.still());
            sum = float4(sum.xyz + sum.w * v.xyz, sum.w * (1.0 - v.w));
        }
        [ForceUnroll] for (uint i = 0; i < 4u; ++i) of[i] = open[i] ? sum : of[i];
    }
};
// A part of a texel or a pixel, `share` of it, with the cards that lie before it, and `layer` where it is behind that too,
// which itself lies behind the cards up to `glass`.
void cardsBefore(CardsTo cards, uint rank, float share, bool covered, uint glass, Layer layer, inout float4 a, inout float3 b) {
    const float4 all_ = cards.upTo(rank);
    if (covered && glass <= rank) {
        const float4 before = cards.upTo(glass);
        a = layer.through * all_.w * a + share * (before.w * layer.ow + float4(before.xyz + layer.through * (all_.xyz - before.xyz), 0));
        b = layer.through * all_.w * b + share * before.w * layer.s;
        return;
    }
    if (covered) {
        a = layer.through * a + share * layer.ow;
        b = layer.through * b + share * layer.s;
    }
    a = all_.w * a + float4(share * all_.xyz, 0);
    b *= all_.w;
}
// A pixel over which nothing moves, by its samples, each among the cards; `samplesOf` with them.
Samples samplesAmong(uint2 xy, uint tile) {
    Cards* all_ = cardsOf();
    const ViewRef r = g.views[0];
    Samples to;
    float2 sheet = float2(0);
    if ((g.p->flags & LAYERED) != 0u) sheet = r.near1.Load(int3(xy, 0));
    if (overlays() < 2u && sheet.y != 0.0) {
        float4 ow;
        float3 s;
        storedPixel(r, xy, ow, s);  // its see-through surfaces with what is behind them, as one
        for (uint j = 0; j < 4u; ++j) to.ow[j] = ow, to.s[j] = s;
    } else if (overlays() < 2u) to = samplesOf<false>(xy);
    else to = samplesOf<true>(xy);
    const DescriptorHandle<Texture2DMS<float>> depth = cardsRef()->depth;
    CardsTo cards = CardsTo();
    const float near = sheet.x;
    const uint glass = near > 0.0 ? cardRankOf(all_, 0u, near) : kRankMask;
    if (near > 0.0) cards.ask(glass);
    uint rank[4];
    for (uint j = 0; j < 4u; ++j) {
        rank[j] = loadMS(r.raster, int2(xy), int(j)).w == 0.0 ? all_->count : cardRank(all_, 0u, loadMS(depth, int2(xy), int(j)));
        cards.ask(rank[j]);
    }
    cards.walk(xy, tile, 0.5);
    // Where a card shows between the glass and what is solid there, the pixel's glass is taken as one sheet over both.
    const float4 before = cards.upTo(glass);
    bool between = false;
    for (uint j = 0; j < 4u; ++j) between = between || (rank[j] > glass && any(cards.upTo(rank[j]) != before));
    Layer layer = {float4(0), float3(0), 1.0};
    if (between) {
        float4 display = float4(0);
        if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(int3(xy, 0));
        layer = layerOf(r.glass.Load(int3(xy, 0)), display);
    }
    for (uint j = 0; j < 4u; ++j) {
        if (between) {
            const float4 c = loadMS(r.raster, int2(xy), int(j));
            to.ow[j] = c.w > 0.0 ? float4(0, 0, 0, 1) : float4(c.xyz, 0);
            to.s[j] = c.w > 0.0 ? c.xyz : float3(0);
        }
        cardsBefore(cards, between ? rank[j] : min(rank[j], glass), 1.0, between, glass, layer, to.ow[j], to.s[j]);
    }
    return to;
}
#endif
// A tile's cards where they lie over all of the views: their mean light, and what they let through of the views' own from
// `from` to `to` of the shutter.
struct CardsOver {
    uint4 of;
    __init(uint2 pixel) {
        Cards* cards = cardsOf();
        of = cards->light[pixel.y * cards->size.x + pixel.x];
    }
    float3 light() { return float3(unpackHalf2(of.x), unpackHalf2(of.y).x); }
    float mean() { return unpackHalf2(of.y).y; }
    float before(float t) {  // the sum up to there
        const float at = t * float(kMoments);
        const uint whole = min(uint(at), kMoments - 1u);
        float sum = 0.0;
        [ForceUnroll] for (uint i = 0; i < kMoments; ++i)
            if (i <= whole) sum += (i < whole ? 1.0 : at - float(whole)) * float(of[2u + i / 4u] >> 8u * (i % 4u) & 0xffu);
        return sum / 255.0;
    }
    float through(float from, float to) { return (before(to) - before(from)) / ((to - from) * float(kMoments)); }
};

// What the views show at a pixel at `t`, which is of view k's part of the shutter: where view `v` has the solid surface, and the transparent layer
// over that. False: both views hide it (never with `again`).
struct Found { uint v, seen; float2 at, motion; Over over; Layer layer; float near; };  // `motion`: the solid surface's, over the view's part
bool findAt<let kind : uint, let again : bool>(uint k, uint tile, float2 at, float t, inout Starts starts, inout bool moved, out Found to) {
    const ViewRef r = g.views[k];
    const bool one = kind == AMONG_CARDS && onlyFirst(tile);
    uint from = k, fromGlass = k;
    Hit hit = {at - past(r, t) * starts.here, 0.0, starts.here};
    if (!one) hit = place<0, again>(k, tile, at, t, starts.own, starts.solid, starts.here, from);
    moved = moved || from != k || any(abs(hit.motion) > kStill);
    to.v = from, to.seen = k, to.at = hit.at, to.motion = hit.motion, to.over = Over.Nothing, to.near = kNone;
    to.layer = {float4(0), float3(0), 1.0};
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
    to.seen = fromGlass, to.near = on.near;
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
// Whether one of the motions that the pixel's reads start from brings something here at an end of the moment that is nearer than
// what was found in its middle, `passing.near`: a thing's edge, or a thing that is narrower than its way. `f` and `part`: the
// moment's middle and length, over the view's part of the shutter. The nearest of them.
bool passes(ViewRef r, Starts starts, float2 at, float f, float part, float2 found, inout Taken passing, out float2 place, out float2 goes) {
    place = goes = float2(0);
    bool some = false;
    if (starts.own < 2u) return false;
    for (uint m = 0; m < min(starts.own, 4u); ++m) {
        const float2 v = starts.solid.v[m];
        if (!longWay(part * v) || between(v, found) <= g.p->tolerance) continue;
        for (int side = -1; side <= 1; side += 2) {
            const int3 on = clamped(at - (f + 0.5 * float(side) * part) * v);
            const float2 its = r.motion0.Load(on);
            if (between(its, v) > g.p->tolerance || !behind(passing.near, solidNear(r, on))) continue;
            passing.motion = its;
            passing.near = solidNear(r, on);
            place = at - f * its;
            goes = part * its;
            some = true;
        }
    }
    return some;
}
// A pixel's light then, in a moment that is `lasts` of the shutter.
bool lightAt<let kind : uint, let again : bool>(uint k, uint tile, float2 at, float t, float lasts, inout Starts starts, inout bool moved, out float4 c, out float3 d) {
    const ViewRef r = g.views[k];
    c = float4(0);
    d = float3(0);
    if (kind == PLAIN || kind == ALONG_GLASS || (g.kinds[tile] & kOne) != 0u) {
        moved = moved || any(abs(starts.here) > kStill);
        const float2 place = at - past(r, t) * starts.here, goes = past(r, r.time.x + lasts) * starts.here;
        if (kind == GLASS) lightUnder(r, place, goes, {Take.All, float2(0), 0.0}, Over.Whole, {float4(0), float3(0), 1.0}, 0.0, c, d);
        else if (kind == ALONG_GLASS) lightOf<true>(r, place, c, d);
        else lightWithin(r, place, goes, c, d);
        return true;
    }
    Found found;
    if (!findAt<kind, again>(k, tile, at, t, starts, moved, found)) return false;
    float near = 0.0;
    [loop] for (uint v = 0; v < (again ? 3u : 2u); ++v) {
        if (v != found.v) continue;
        // What lies under the nearest surfaces is stored about the places alone that were asked for (openAround).
        const float2 goes = v == 2u ? float2(0) : past(g.views[v], g.views[v].time.x + lasts) * found.motion;
        const bool edge = longWay(goes) && !allGoesBy(g.views[v], found.at, goes, found.motion);
        near = solidNear(g.views[v], clamped(found.at));
        const Taken taken = {edge ? Take.Unhidden : Take.All, found.motion, near};
        if (kind == GLASS) lightUnder(g.views[v], found.at, goes, taken, found.over, found.layer, found.near, c, d);
        else if (edge) lightOnly(g.views[v], found.at, goes, taken, c, d);
        else lightWithin(g.views[v], found.at, goes, c, d);
    }
    // Something nearer that is here for a part of the moment alone, and not in its middle.
    float2 place, goes;
    Taken passing = {Take.Itself, float2(0), near};
    if (!passes(r, starts, at, past(r, t), past(r, r.time.x + lasts), found.motion, passing, place, goes)) return true;
    float4 light;
    float3 display;
    float share;
    if (kind == GLASS) share = lightUnder(r, place, goes, passing, found.over, found.layer, found.near, light, display);
    else share = lightOnly(r, place, goes, passing, light, display);
    c = lerp(c, light, share), d = lerp(d, display, share);
    return true;
}
uint instants(uint k, uint tile) { return g.kinds[tile] >> (8u * k) & 0xffu; }
// The part of the shutter that a view is looked up for in a tile: its own half, or all of it.
float2 partOf(uint k, uint tile) { return onlyFirst(tile) ? float2(0.0, 1.0) : g.views[k].time.yz; }
#include "shutter_among.slang"
bool cardsMove(uint tile) { const CardWord word = CardWord(cardsOf()->tiles[tile]); return word.word != 0u && !word.still(); }

// What a kernel leaves of a pixel.
#ifdef CODES
groupshared float3 groupPicture[kTile * kTile];
void leave(uint2 out, float3 linear) {
    const uint2 at = (out + g.p->margin) % kTile;
    const float3 kept = roundHalf3(linear);  // what the picture would hold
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
    uint2 part = uint2(0u);
    if (CODES == 10) {
        Kept42 kept;
        if (mine) kept = keep42<8>(to.rows, block42(picture, to.extent, false, 4u * block.x, 2u * block.y), place, g.bytes, to.stride, block.y, block.x);
        GroupMemoryBarrierWithGroupSync();
        uint2 words[3];
        if (mine) {
            write42<8>(kept, place, int2(picture.origin / 2u), int2(even / 2u), g.bytes, to.stride, chroma, block.y, block.x, words);
            part = cellPart10(block, words);
        }
    } else if (mine) part = cellPart(block, nv12Block(picture, to.extent, to.rows, g.bytes, to.stride, chroma, block.y, block.x));
    closeCell<kTile * kTile / 8u>(g.cells, part, i, picture.origin.y / kTile * ((even.x + kTile - 1u) / kTile) + picture.origin.x / kTile);
}
#else
void leave(uint2 out, float3 linear) { g.picture[out] = roundHalf4(float4(linear, 1)); }
#endif
void shade<let kind : uint, let again : bool>(uint tile, uint2 xy) {
    const uint2 out = xy - g.p->margin, extent = g.p->size - 2u * g.p->margin;
    if (any(xy < g.p->margin) || any(out >= extent)) return;
    uint4 raw = uint4(0u);
#ifndef BARE
    if (overlays() > 1u) {
        raw = overlayOf(0u, out, extent.x);
        bool varies = false;
        for (uint k = 1; k < overlays(); ++k) varies = varies || any(overlayOf(k * kOverlays / overlays(), out, extent.x) != raw);
        if (varies) {
#ifndef GIVEN
            if (again) {  // among cards those are csHiddenOverCards'
                if (kind != AMONG_CARDS && kind != AMONG_STILL) shadeOver<kind, true>(tile, xy);
            } else
#endif
                list(g.varied, xy);
            return;
        }
    } else if (g.overlay != nullptr) raw = overlayRecord(g.overlay, (uint4*)g.over, out, extent.x);
#endif
    const OverlayRec ov = unpackOverlay(raw);
    if (ov.a == 1.0) {  // nothing of the views is seen
        leave(out, srgbDecode(ov.o));
        return;
    }
    const float2 at = float2(xy) + 0.5;
    float4 ow = float4(0);
    float3 s = float3(0);
    // A tile that is read as one whole along its way has none over it (tile_class.slang's withCards).
    const bool among = kind == AMONG_CARDS || kind == AMONG_STILL, over = kCards && !among && kind != ALONG && kind != ALONG_GLASS && (g.kinds[tile] & kOverCards) != 0u;
    if (kind == COVERED) {
        leave(out, closeRun(float4(CardsOver(out).light(), 0), float4(s, 1), ov));
        return;
    }
    bool moved = kind == AMONG_CARDS && cardsMove(tile);
    if (kind == ALONG || kind == ALONG_GLASS) {
        const float2 motion = oneMotion<kind == ALONG_GLASS ? 1u : 0u>(tile, at);
        moved = any(motion != 0.0);
        // Where what is seen here at the shutter's two ends is in the view.
        if (moved) lightAlong<kind == ALONG_GLASS>(g.views[0], at - past(g.views[0], 0.0) * motion, at - past(g.views[0], 1.0) * motion, ow, s);
    } else if (kind == AMONG_CARDS) {
        MeanLight mean = {float4(0), float3(0)};
        if ((moved || (g.kinds[tile] & 0xffffu) != 0u) && !alongCards<again>(tile, xy, 1u, moved, mean)) {
            hide(xy);
            return;
        }
        ow = mean.ow, s = mean.s;
    } else if (kind != STILL && kind != AMONG_STILL && (g.kinds[tile] & 0xffffu) != 0u) {
        CardsOver cards;
        if (over) cards = CardsOver(out);
        bool hidden = false;
        for (uint k = 0; k < (onlyFirst(tile) ? 1u : g.p->views); ++k) {
            const float2 part = partOf(k, tile);
            const float share = part.y - part.x;
            const uint n = max(instants(k, tile), 1u);
            Starts starts = startsOf<kind>(k, tile, xy);
            float4 a = float4(0);
            float3 b = float3(0);
            for (uint i = 0; i < n; ++i) {
                float4 c;
                float3 d;
                if (!lightAt<kind, again>(k, tile, at, part.x + share * (float(i) + 0.5) / float(n), share / float(n), starts, moved, c, d)) hidden = true;
                if (over) {
                    if (kind != GLASS) apart(c, d);
                    const float through = cards.through(part.x + share * float(i) / float(n), part.x + share * float(i + 1u) / float(n));
                    c *= through, d *= through;
                }
                a += c;
                b += d;
            }
            ow += share / float(n) * a;
            s += share / float(n) * b;
        }
        if (!again && hidden) {
            hide(xy);
            return;
        }
    }
    // Over the shutter's mean, which has no samples: at an overlay's edge they are kept apart only where nothing moved.
    if (!moved) {
        if (among) under(samplesAmong(xy, tile), ov, ow, s);
        else sharp<kind != PLAIN && kind != ALONG && kind != GENERAL>(xy, ov, ow, s);
        if (over) {
            const float through = CardsOver(out).mean();
            ow *= through, s *= through;
        }
    } else if (kind != GLASS && !among && !over) apart(ow, s);
    if (over) ow.xyz += CardsOver(out).light();
    leave(out, closeRun(ow, float4(s, 1), ov));
}
// The same where the overlay is another one at another step: the light of a step's part of the shutter under that step's
// own, and steps in a row that have the same one as one run, as a frame of plain steps has them (compose_common.slang).
void shadeOver<let kind : uint, let again : bool>(uint tile, uint2 xy) {
    const uint2 out = xy - g.p->margin;
    const uint width = g.p->size.x - 2u * g.p->margin, steps = kOverlays, half = steps / 2u;
    const float2 at = float2(xy) + 0.5;
    float4 ow[kOverlays];
    float3 s[kOverlays];
    bool hidden = false, moved = kind == AMONG_CARDS && cardsMove(tile);
    if (kind == AMONG_CARDS) {
        LightOfSteps each;
        [ForceUnroll] for (uint j = 0; j < kOverlays; ++j) each.ow[j] = float4(0), each.s[j] = float3(0);
        if (moved || (g.kinds[tile] & 0xffffu) != 0u) hidden = !alongCards<again>(tile, xy, steps, moved, each);
        ow = each.ow, s = each.s;
    } else if ((g.kinds[tile] & 0xffffu) != 0u)
        for (uint h = 0; h < 2u; ++h) {
            const bool one = onlyFirst(tile);  // the first view for both halves
            const uint k = one ? 0u : h, every = one ? steps : half;
            const uint n = max((instants(k, tile) + every - 1u) / every, 1u);
            Starts starts = startsOf<kind>(k, tile, xy);
            for (uint j = h * half; j < (h + 1u) * half; ++j) {
                float4 a = float4(0);
                float3 b = float3(0);
                for (uint i = 0; i < n; ++i) {
                    float4 c;
                    float3 d;
                    if (!lightAt<kind, again>(k, tile, at, (float(j) + (float(i) + 0.5) / float(n)) / float(steps), 1.0 / float(n * steps), starts, moved, c, d)) hidden = true;
                    a += c;
                    b += d;
                }
                ow[j] = a / float(n);
                s[j] = b / float(n);
                if (kind != GLASS) apart(ow[j], s[j]);
            }
        }
    if (!again && hidden) {
        hide(xy);
        return;
    }
    Samples still;
    if (!moved) {
        if (kind == AMONG_CARDS) still = samplesAmong(xy, tile);
        else still = samplesOf<kind == GLASS>(xy);
    }
    float3 sum = float3(0), light = float3(0);
    float4 behind = float4(0);
    uint4 raw = overlayOf(0u, out, width);
    uint run = 0u;
    for (uint j = 0; j < steps; ++j) {
        const OverlayRec ov = unpackOverlay(raw);
        if (!moved) under(still, ov, ow[j], s[j]);
        behind += ow[j];
        light += s[j];
        ++run;
        const uint4 next = j + 1u < steps ? overlayOf(j + 1u, out, width) : uint4(0u);
        if (j + 1u < steps && all(next == raw)) continue;
        sum += float(run) * closeRun(behind, float4(light, float(run)), ov);
        behind = float4(0);
        light = float3(0);
        run = 0u;
        raw = next;
    }
    leave(out, sum / float(steps));
}
#ifdef GIVEN
static const bool kAgain = true;  // the layer under the nearest surfaces is there already
#else
static const bool kAgain = false;
#endif
// `which`: the tiles' list (tile_class.slang's listOf).
void shadeTile<let kind : uint>(uint3 gid, uint3 lid, uint i) {
    const uint2 tile = tileOf(g.queue, g.which, gid.x);
    shade<kind, kAgain>(tile.y * g.p->tiles.x + tile.x, tile * kTile + lid.xy);
#ifdef CODES
    codes(tile, i);
#endif
}
#ifndef MOTION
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
    if (all(out < g.p->size - 2u * g.p->margin)) leave(out, g.picture.Load(int3(out, 0)).xyz);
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
#ifndef BARE
void shadeListed<let kind : uint, let again : bool>(uint* from, uint i) {
    if (i >= from[3]) return;
    const uint2 xy = uint2(from[kHiddenHead + i] & 0xffffu, from[kHiddenHead + i] >> 16u);
    const uint tile = xy.y / kTile * g.p->tiles.x + xy.x / kTile;
    if (again) shade<kind, true>(tile, xy);
    else shadeOver<kind, kAgain>(tile, xy);
}
#ifndef GIVEN
[shader("compute")]
[numthreads(256, 1, 1)]
void csHidden(uint3 id : SV_DispatchThreadID) { shadeListed<GENERAL, true>(g.counts, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csHiddenGlass(uint3 id : SV_DispatchThreadID) { shadeListed<GLASS, true>(g.counts, id.x); }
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
void csHiddenCards(uint3 id : SV_DispatchThreadID) { shadeListed<AMONG_CARDS, true>(g.counts, id.x); }
// In a frame of several overlays every such pixel is made as one where they differ, which gives the same where they don't.
[shader("compute")]
[numthreads(256, 1, 1)]
void csHiddenOverCards(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.counts[3]) return;
    const uint at = g.counts[kHiddenHead + id.x];
    const uint2 xy = uint2(at & 0xffffu, at >> 16u);
    shadeOver<AMONG_CARDS, true>(xy.y / kTile * g.p->tiles.x + xy.x / kTile, xy);
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csOverCards(uint3 id : SV_DispatchThreadID) { shadeListed<AMONG_CARDS, false>(g.varied, id.x); }
#endif
[shader("compute")]
[numthreads(256, 1, 1)]
void csOver(uint3 id : SV_DispatchThreadID) { shadeListed<GENERAL, false>(g.varied, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csOverGlass(uint3 id : SV_DispatchThreadID) { shadeListed<GLASS, false>(g.varied, id.x); }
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
