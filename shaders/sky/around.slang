// How much of the light from all round arrives at each surface of each pixel, by rays over the half sphere that neighbours
// share (cpp/render/sky/sky.h says what goes in and comes out; perf/tools/shadows has the study and its numbers).
//
// A surface asks a few directions, by the cosine about its normal, its neighbours in a block of 4 x 4 the others, and a
// small filter along the surface puts them together; how far it reaches follows from how near the things in the way are.
// The directions repeat every 8 pixels and are the same in every frame, so nothing here reads another frame and nothing
// boils. Kernels come in the order below; `Ask` says whose rays they are.
//
//   key views (Ask::All)    every surface asks
//   what moves (Ask::Moved) a node of its own, over every second of a key view's pixels each way, of a view's surfaces. csNear: tiles where a
//                           moving thing shows or can cover much of a surface's half sphere. There a still surface asks
//                           what is taken from it, a moving one for all of its light
//   a frame (Ask::Fresh)    what the key views before and after it hold, less what is taken; what moves, from the node before;
//                           and the tiles where a surface finds nothing, which then asks for itself. csKnots: a surface in
//                           every fourth pixel each way. csApart: which pixels are not between four of their own, and which
//                           of those csMissing is to look for. Both take light from the key views' cells, and what the
//                           cells don't tell is left to csKnotsLeft and csLeft, which look at their pixels
//
// after each of which come csAsk, csEdges, csAlone, csOwn, csAcross, csDown and csSettle.
//
// While a frame is worked on its product says of a surface that waits for rays kWaits overhead, or kWaitsMoving, and of any
// other what it has, which stands beside the rays of its neighbours in the filter as it is. A surface that no light falls on
// is kNoLight, and no neighbour takes from it.
import palladion.gpu.push;
#include "../view3d/surfaces.slang"
#include "../view3d/copied.slang"
#include "parts.slang"
#include "../rays/let_by.slang"
#include "../rays/nearest.slang"


struct SkyPoint {
    float3 way;     // about a normal along z
    float x, y;     // where in the pixel the ray leaves, from its middle
    float weight;   // of what it finds in Opens' sums, over the half sphere: any 64 of them that begin at a multiple of 64 give
                    // an open one's exactly
    uint moment;    // of the shutter's kMoments: the ray's, under kOverShutter
    float pad;
};
struct KeyPlace {
    SurfaceCamera camera;
    float3 from;      // the camera's origin, in the frame's space
    float pad;
    float4 ahead;     // xyz: a way's depth
    float4 x, y;      // a point's pixel: dot(way, xyz) / depth, or dot(way, xyz) where nothing is in perspective
};
struct MoverBox {
    float4 row[3];    // the frame's space to the thing's own, its box's middle at 0
    float3 half;
    float felt;       // how many times over what it can cover counts: more, as it nears the frame from which it is still
};
static const uint kPoints = 256u, kBoxes = 64u;
static const uint kMoved = 1u;  // something moves, and `now` holds what it takes and what arrives at it
static const uint kOpen = 2u;   // nothing that stands still is in anything's way: there are no key views, and none is needed
static const uint kParts = 4u;  // the product is what an open surface's light is to be multiplied by, not that light
static const uint kFront = 8u;  // the nearest see-through surfaces, which are in no key view: all of them ask as what moves does
// Each ray is of one moment of the shutter, its point's: it meets what moves where it is then, and leaves a surface that moves
// from where that is then. So a place is told of its light in the whole shutter, and what stands still is told the same in
// either view of a blurred frame. A surface that changes its shape, and every copy where some move, is as it stands at the
// view's step.
static const uint kOverShutter = 128u;
static const uint kFromFirst = 64u;  // a blur's second view: what the first has shown too is lit as it was there
static const uint kNoSky = 32u;  // only a fill's light is asked for: what stands past its reach is not looked for, and Opens is told of what it leaves
static const float4 kWaits = float4(-1, 0, 0, 0), kWaitsMoving = float4(-2, 0, 0, 0), kNoLight = float4(0, 0, 0, -1);
static const float kOfMoving = 2.0;  // engine.sky_now adds it to the fill's part where it is a moving surface's own light

// A node's values, in stream memory; sky.h's Frame. After it, by `draws` and `through`, two tables: view3d::chunk_draws,
// with the upper bit of a draw that moves; and view3d::Takes (rays/let_by.slang), where some caster is translucent or has holes.
struct SkyFrame {
    SurfaceCamera camera;
    uint rays;        // of a surface, shared with neighbours: 4
    uint own;         // of a surface that asks for itself
    uint mask;        // the shutter's moments that the view's step stands for
    uint room;        // records of the pixels' other surfaces
    uint list;        // surfaces that may ask for themselves
    uint keys;        // key views: 0 to 2
    uint boxes;       // things that move
    uint draws;       // where that table begins, in words from the end of this
    float reach;      // metres: what stands further off takes nothing of a fill
    float weight;     // of the second key view
    uint through;     // as `draws`; 0: nothing is translucent
    uint flags;       // kMoved, kOpen, kParts, kFront, kNoSky, kFromFirst, kOverShutter
    uint by;          // the view's surfaces are those of every `by`th pixel each way
    uint carry;       // as `draws`: three rows a draw, which take a point of its to where it was in the view that `now` is of;
                      // 0: nothing has moved since
    float fine;       // of four knots that differ by more, those between look for themselves
    uint pad0;
    float3 glassLo;   // what everything translucent that is in the way lies within
    uint moves;       // as `draws`: how things move in the shutter (moverOf); 0: nothing does
    float3 glassHi;
    float pad2;
    KeyPlace key[2];
    KeyPlace now;     // the view that holds what moves
    KeyPlace first;   // and under kFromFirst that view
    MoverBox box[kBoxes];
    SkyPoint point[kPoints];
};
uint* after(SkyFrame* f) { return (uint*)(f + 1); }

// What a surface's rays have found, kept while it is worked on. Shares of the rays asked: 4 words; and where it is open: 4.
struct Found {
    float3 out;    // got out, as overhead, horizon and ground take it
    float free;    // the way was free, for a fill
    float3 asked;  // as `out`, were nothing in the way
    float whole;   // as `free`, the same: the two are shared as far as different things in the way let them, and so apart
    uint goes;     // 0 a surface that shares; else it has asked for itself, and 1 shares on along its row, 2 along its
                   // column, 3 with nobody
    Opens opens;
};
uint4 packFound(Found v) {
    return uint4(halves(v.out.xy), halves(float2(v.out.z, v.free)), halves(v.asked.xy), halves(float2(v.asked.z, 0.0)) | uint(saturate(v.whole) * 16383.0 + .5) << 16 | v.goes << 30);
}
Found unpackFound(uint4 w) {
    Found o;
    const float2 low = floats(w.y);
    o.out = float3(floats(w.x), low.x);
    o.free = low.y;
    o.asked = float3(floats(w.z), floats(w.w).x);
    o.whole = float(w.w >> 16 & 0x3fffu) / 16383.0;
    o.goes = w.w >> 30;
    o.opens = (Opens)0;
    return o;
}
uint4 packWorked(Opens v) { return uint4(halves(v.a.xy), halves(v.a.zw), halves(v.b.xy), halves(v.b.zw)); }
Opens worked(uint4 w) {
    Opens o = { float4(floats(w.x), floats(w.y)), float4(floats(w.z), floats(w.w)) };
    return o;
}

// A key view's product. A frame looks up a few hundred thousand places in it, and what they cost is the memory that they
// touch: so all of a pixel is in one place, and those next to it are near, 4 x 4 of them after one another.
struct KeyPixel {
    uint2 k;      // its first surface's, as Surfaces::k; 0, or how many alone: there is none, or no light falls on it
    uint2 light;  // kAroundForm's halves
    uint2 open;   // packOpens
};
// And once more by those cells, which is less still to touch. A cell tells of up to two things in it, each near enough flat
// there and with a light that changes evenly: where it lies, its light in the cell's middle, and what a pixel to the right
// and one down add.
struct KeyPatch {
    uint flat;   // its normal in 16 bits, and which of the cell's pixels it is, their rows in order; 0: there is none
    float at;    // its plane, as `along` has it
    uint2 light;
    uint2 more;  // eight numbers of eight bits (stepsOf)
    uint2 open;  // packOpens, in the middle; elsewhere it follows the light
};
static const uint kCell = 4u, kPatches = 2u;
uint2 cellsOf(uint2 size) { return (size + kCell - 1u) / kCell; }
uint pixelIn(uint2 size, uint2 p) {
    const uint2 cell = p / kCell, on = p - cell * kCell;
    return (cell.y * cellsOf(size).x + cell.x) * kCell * kCell + on.y * kCell + on.x;
}
static const float kStep = .7;
// By the square: a slope that eight bits as they are would round to none is what a wide shade has, which then goes down in stairs.
float4 bytesOf(uint w) {
    const float4 b = (float4(uint4(w, w >> 8, w >> 16, w >> 24) & 255u) - 127.0) / 127.0;
    return b * abs(b);
}
float4 stepsOf(float4 light, uint w) { return bytesOf(w) * (light + .01) * kStep; }
uint stepBytes(float4 light, float4 step) {
    const float4 part = clamp(step / ((light + .01) * kStep), -1.0, 1.0);
    const uint4 b = uint4(sign(part) * sqrt(abs(part)) * 127.0 + 127.5);
    return b.x | b.y << 8 | b.z << 16 | b.w << 24;
}
// `px`: from the cell's middle, in pixels.
void patchAt(KeyPatch v, float2 px, out float4 light, out Opens opens) {
    const float4 middle = aroundOf(v.light);
    light = max(middle + stepsOf(middle, v.more.x) * px.x + stepsOf(middle, v.more.y) * px.y, 0.0);
    opens = opensOf(v.open);
    const float by = (light.x + light.y + light.z + 1e-4) / (middle.x + middle.y + middle.z + 1e-4);
    opens.a *= by, opens.b *= by;
}

// What a frame takes from.
struct From {
    KeyPixel* keyPixels[2];
    uint* keyRest[2];  // by pixel, where its other surfaces begin; then those, k, light and Opens together
    KeyPatch* keyCells[2];
    DescriptorHandle<Texture2D<uint2>> nowK;  // the surfaces that `now` is of, each `nowBy`th pixel's: k, `more` and `rest`;
                                              // and what it holds of them
    DescriptorHandle<Texture2D<uint>> nowMore;
    DescriptorHandle<Texture2D<float4>> nowLight, nowA, nowB;
    uint4* nowOthers;
    uint4* nowRest;
    uint nowRoom;      // records of the last
    uint nowBy;
    uint keyRoom[2];   // and of the key views' other surfaces
    uint* copies;      // the product of engine.copies, where copies have moved since the view that `now` is of
    CopiedPlaces places;  // `then`: that view's
    uint draws, pad;   // how many there are: the word of every copy's chunk (surfaces.slang, drawIn)
    uint4* knots;      // the product's (Knots::at)
    uint4* firstKnots;  // under kFromFirst the first view's product, and the surfaces that it is of
    DescriptorHandle<Texture2D<uint2>> firstK;
    DescriptorHandle<Texture2D<uint>> firstMore;
    DescriptorHandle<Texture2D<float4>> firstLight, firstA, firstB;
    uint4* firstOthers;
    uint4* firstRest;
    uint firstRoom, pad1;
};
CopiedPlaces* placesOf(From* f) { return (CopiedPlaces*)(uint64_t(f) + 128u); }  // Metal takes no field's address
struct Push<Light> {
    SkyFrame* frame;
    uint* lists;    // kHead words, then three lists of tiles; of a frame's, among the former where its knots are
    [MayBeNullIn("csAcross csDown csSettle")]  // inList's part
    uint* own;      // kOwnHead words, then the surfaces that ask for themselves, two words each
    [MayBeNullIn("csNear")]  // the same
    uint4* work;    // Found by pixel and then by Surface::index; as much again between the filter's two passes; and as much as
                    // that for their Opens. csKnots says what a frame's first have in it
    [MayBeNullIn("csOwnAll csOwnMoved csOwnFresh csExact")]  // a number to them
    uint* edge;     // to *Own*, which band they are; else by 4 x 4: how far off what is in the way stands, metres, two halves:
                    // for the sky, for a fill. Less than 0 where the rays agree; 0 where nothing is in the way
    uint4* others;  // Surfaces::rest
    [MayBeNullIn("csExact")]  // but in its last turn
    uint4* rest;    // the product's
#ifdef TAKE
    uint64_t from;  // From
#elif defined(KEEP)
    KeyPixel* pixels;
    uint* keptRest;
    KeyPatch* cells;
#endif
#if defined(TAKE) || defined(KEEP)
    uint2 part;     // see inList
#endif
#ifndef KEEP
    Light light;    // the product's first surfaces: Round's three
    Light openA, openB;
#endif
    DescriptorHandle<Texture2D<uint2>> k;  // and these three with `others`, the view's Surfaces
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
#if !defined(TAKE) && !defined(KEEP)
    CastScene scene;   // all that casts
    CastScene moving;  // of that, what moves, and what stands still
    CastScene still;
#endif
};
[[vk::push_constant]] ConstantBuffer<Push<uint2>> g;

#ifndef KEEP
// A frame's knots; of another view none.
static const uint kKnotsAt = 14u;  // of `lists`: csApart says there where they are, for the kernels with rays, whose block is full
static const uint kKnotted = 16u;  // of SkyFrame::flags
#ifdef TAKE
uint4* knotted() { return ((From*)g.from)->knots; }
#else
uint4* knotted() { return *(uint4**)(g.lists + kKnotsAt); }
#endif
Knots knotsOf() {
    Knots o = { knotted(), uint2(g.frame->camera.width, g.frame->camera.height) };
    return o;
}
bool isBetween(int2 p) { return (g.frame->flags & kKnotted) != 0u && !knotsOf().apart(p); }
// The words of a handle are a texture to read or to write, as the pass has it. In Metal no words are one: there the block
// once more has it as what it is, and it may be read as one to write.
[[vk::push_constant]] ConstantBuffer<Push<DescriptorHandle<RWTexture2D<float4>>>> gMetal;
[ForceInline] float4 load(uint2 words, DescriptorHandle<RWTexture2D<float4>> texture, int2 p) {
    __target_switch {
    case metal: return texture.Load(p);
    default: return DescriptorHandle<Texture2D<float4>>(words).Load(int3(p, 0));
    }
}
[ForceInline] float4 loadBack(uint2 words, DescriptorHandle<RWTexture2D<float4>> texture, int2 p) {  // where the pass writes it too
    __target_switch {
    case metal: return texture.Load(p);
    default: return DescriptorHandle<RWTexture2D<float4>>(words).Load(p);
    }
}
[ForceInline] void store(uint2 words, DescriptorHandle<RWTexture2D<float4>> texture, int2 p, float4 v) {
    __target_switch {
    case metal: texture.Store(p, v); return;
    default: DescriptorHandle<RWTexture2D<float4>>(words).Store(p, v); return;
    }
}
float4 lightAt(int2 p) { return load(g.light, gMetal.light, p); }
float4 lightBack(int2 p) { return loadBack(g.light, gMetal.light, p); }
void setLight(int2 p, float4 v) { store(g.light, gMetal.light, p, v); }
void setOpens(int2 p, Opens v) { store(g.openA, gMetal.openA, p, v.a), store(g.openB, gMetal.openB, p, v.b); }
Opens opensAt(int2 p) {
    Opens o = { load(g.openA, gMetal.openA, p), load(g.openB, gMetal.openB, p) };
    return o;
}
Opens opensAt(DescriptorHandle<Texture2D<float4>> a, DescriptorHandle<Texture2D<float4>> b, int2 p) {
    Opens o = { a.Load(int3(p, 0)), b.Load(int3(p, 0)) };
    return o;
}
#endif
Opens allOpen(float open) {
    Opens o = { float4(open * kAllOpen, 0, 0, 0), 0.0 };
    return o;
}
Opens plus(Opens x, Opens y, float share) {
    x.a += y.a * share, x.b += y.b * share;
    return x;
}
Opens times(Opens x, float share) {
    x.a *= share, x.b *= share;
    return x;
}

// Those that ask for themselves do so by bands, a dispatch each: nothing else can have the GPU until a dispatch with rays
// ends, and all of a key view's in one may be a tenth of a second. A band is 67 million rays, and the last has all the rest.
// node.cpp's.
static const uint kBands = 16u, kFrameBands = 4u, kBand = 1u << 18, kFrameBand = 1u << 21;  // surfaces
static const uint kBandSizes = 16u;                    // of `own`: the bands' arguments, 4 words each
static const uint kHead = 16u, kOwnHead = kBandSizes + 4u * kBands;  // words
static const uint kKeptWords = 6u;                     // of one of a key view's other surfaces: k, light and Opens
static const uint kAsk = 0u, kEdge = 1u, kNear = 2u;   // the lists of tiles, their dispatches' arguments 4 words each
static const uint kOwnCount = 4u, kOwnRest = 5u, kOwnGiven = 6u;  // of `own`, after its dispatch's arguments
static const uint kMissing = 8u;                                  // and csMissing's, with how many it has
static const uint kKnotsLeft = 12u;                               // and csKnotsLeft's

bool noSky() { return (g.frame->flags & kNoSky) != 0u; }
uint2 size() { return uint2(g.frame->camera.width, g.frame->camera.height); }
uint2 blocks() { return (size() + 3u) / 4u; }
uint2 tilesOf() { return (size() + 7u) / 8u; }
uint tileList(uint which) { return kHead + which * tilesOf().x * tilesOf().y; }
void openLists() {
    [ForceUnroll] for (uint k = 0; k < 3; ++k) g.lists[4u * k + 1u] = g.lists[4u * k + 2u] = 1u;
    for (uint k = 0; k < kBands; ++k) g.own[kBandSizes + 4u * k + 1u] = g.own[kBandSizes + 4u * k + 2u] = 1u;
    g.own[kOwnGiven] = g.frame->list, g.own[kOwnGiven + 1u] = g.frame->room;
}
void list(uint which, uint2 tile) {
    uint o;
    InterlockedAdd(g.lists[4u * which], 1u, o);
    g.lists[tileList(which) + o] = tile.x | tile.y << 16;
}
uint2 tileAt(uint which, uint group) {
    const uint t = g.lists[tileList(which) + group];
    return uint2(t & 0xffffu, t >> 16);
}
// Where a device holds one dispatch to some milliseconds (a Mac's), a pass is several, each of some rows of tiles or of some
// groups of its list. Where such a part begins stands, in the modules with rays, in the first of `openB`, `own` and `work`
// that the pass has none of; and beside it 1 where the groups are not the list's own number (rays/parts.h), so that some have
// nothing to do.
bool inList(inout uint group, uint which, uint2 part) {
    group += part.x;
    return part.y == 0u || group < g.lists[4u * which];
}
uint2 wordsOf(uint64_t v) { return uint2(uint(v), uint(v >> 32)); }
// Of a block with a surface that shares with nobody and with no other edge: its tile is looked through, and nobody takes it for a
// distance.
static const float kLoneEdge = 65504.0;
float2 edgeAt(int2 b) {
    const uint w = g.edge[b.y * int(blocks().x) + b.x];
    return floats(w);
}
void setEdge(uint2 b, float2 v) { g.edge[b.y * blocks().x + b.x] = halves(v); }

// ---- a pixel's surfaces -------------------------------------------------------------------------------------------

int3 texel(int2 p) { return int3(p * int(g.frame->by), 0); }  // of the view's surfaces
struct Pixel {
    uint2 first;
    uint count, more;
};
Pixel pixelAt(int2 p) {
    const int3 at = texel(p);
    Pixel o;
    o.first = g.k.Load(at);
    o.count = o.first.y >> 28;
    o.more = o.count > 1u ? g.more.Load(at) : 0u;
    return o;
}
uint indexIn(Pixel x, uint k) { return k == 0u ? kFirstSurface : x.more + k - 1u; }
uint2 keyIn(Pixel x, uint k) { return k == 0u ? x.first : g.others[x.more + k - 1u].xy; }
Surface surfaceIn(Pixel x, int2 p, uint k) {
    if (k == 0u) return unpackSurface(x.first, g.s.Load(texel(p)), kFirstSurface);
    const uint4 r = g.others[x.more + k - 1u];
    return unpackSurface(r.xy, r.zw, x.more + k - 1u);
}
// Past the room for the others nothing is kept, and the frame is drawn again.
bool roomFor(uint index) { return index == kFirstSurface || index < g.frame->room; }
#ifndef TAKE
uint workAt(int2 p, uint index) { return index == kFirstSurface ? uint(p.y) * size().x + uint(p.x) : size().x * size().y + index; }
uint betweenAt(int2 p, uint index) { return size().x * size().y + g.frame->room + workAt(p, index); }
uint besides() { return 2u * (size().x * size().y + g.frame->room); }
void keepFound(uint at, Found v) { g.work[at] = packFound(v), g.work[besides() + at] = packWorked(v.opens); }
Found foundAt(uint at) {
    Found v = unpackFound(g.work[at]);
    v.opens = worked(g.work[besides() + at]);
    return v;
}
#endif
#ifndef KEEP
float4 productAt(int2 p, uint index) {
    if (index != kFirstSurface) return roomFor(index) ? aroundOf(g.rest[index].xy) : 0.0;
    if (isBetween(p)) {
        float4 part;
        Opens opens;
        knotsOf().between(p, part, opens);
        return part;
    }
    return lightAt(p);
}
Opens productOpens(int2 p, uint index) {
    if (index != kFirstSurface) return roomFor(index) ? opensOf(g.rest[index].zw) : (Opens)0;
    if (isBetween(p)) {
        float4 part;
        Opens opens;
        knotsOf().between(p, part, opens);
        return opens;
    }
    return opensAt(p);
}
void setProduct(int2 p, uint index, float4 v, Opens opens) {
    if (index == kFirstSurface) setLight(p, v), setOpens(p, opens);
    else if (roomFor(index)) g.rest[index] = uint4(packAround(v), packOpens(opens));
}
#endif
uint drawOf(Surface s) { return drawIn(after(g.frame) + g.frame->draws, s.triangle); }  // the upper bit: it moves
// Whether a surface's light is asked for by itself, and not taken from a key view.
bool ofItsOwn(uint draw) { return draw >> 31 != 0u || (g.frame->flags & kFront) != 0u; }

// A ray begins as far off its surface as the greater of eight of the last bits that its place is told in and Surface::lift,
// as the lamps' do (shadows/trace.slang), or it would meet the triangle it leaves.
static const float kBits = 8.0 / 8388608.0;
struct Spot {
    float3 at, flat, normal;
    float off;            // that
    float3 lift;          // and the way there
    float3 across, down;  // the pixel's two sides on the surface's plane
    Within within;        // and how much of them is its own
    float by;             // of whose pixels it is one
    float3 start(float2 pixel) {  // of a ray from a place in the pixel
        const float2 o = within.at(pixel) * by;
        return at + across * o.x + down * o.y + lift;
    }
};
Spot spotOf(uint2 p, Surface s) {
    const SurfaceCamera c = g.frame->camera;
    // The view's own pixel has its middle where this one has, and is `by` times smaller.
    const float by = float(g.frame->by);
    const float2 px = float2(p) + (s.place + .5 * (by - 1.0)) / by;
    const float3 way = sight(c, px);
    Spot o;
    o.at = c.origin + way * s.depth;
    if (c.perspective == 0.0) o.at += c.across * px.x + c.down * px.y;
    o.flat = s.flat, o.normal = facing(s.normal, s.flat);
    o.within = within(s), o.by = 1.0 / by;
    sides(c, way, s.depth, s.flat, o.across, o.down);
    const float3 large = max(abs(o.at), abs(c.origin));
    o.off = max(kBits * max(max(large.x, large.y), max(large.z, s.depth)), s.lift * sqrt(min(dot(o.across, o.across), dot(o.down, o.down))));
    o.lift = lifted(way, s.flat, o.off);
    return o;
}

// How a surface moves in the shutter: 0, it stands still, or is not asked about over all of it; kShapes; or from 1, whose rows it
// goes by. node.cpp's movers_of.
static const uint kShapes = 1u << 31, kMoments = 8u;
uint moverOf(uint draw) { return g.frame->moves == 0u ? 0u : after(g.frame)[g.frame->moves + 4u + (draw & 0x7fffffffu)]; }
float3 turned(float4* rows, float3 v) { return float3(dot(rows[0].xyz, v), dot(rows[1].xyz, v), dot(rows[2].xyz, v)); }
// Where that is at a moment, which has rows.
Spot spotThen(Spot s, uint mover, uint moment) {
    uint* moves = after(g.frame) + g.frame->moves;
    float4* rows = (float4*)(moves + moves[0]) + 3u * (kMoments * (mover - 1u) + moment);
    s.at = turned(rows, s.at) + float3(rows[0].w, rows[1].w, rows[2].w);
    s.across = turned(rows, s.across), s.down = turned(rows, s.down), s.lift = turned(rows, s.lift);
    // Normals by the inverse's transpose, without its scale.
    const float3 x = cross(rows[1].xyz, rows[2].xyz), y = cross(rows[2].xyz, rows[0].xyz), z = cross(rows[0].xyz, rows[1].xyz);
    const float side = dot(rows[0].xyz, x) < 0.0 ? -1.0 : 1.0;
    const float3 flat = float3(dot(x, s.flat), dot(y, s.flat), dot(z, s.flat)) * side;
    const float3 normal = float3(dot(x, s.normal), dot(y, s.normal), dot(z, s.normal)) * side;
    if (dot(flat, flat) > 0.0) s.flat = normalize(flat), s.normal = normalize(normal);
    return s;
}
// The `n`th of the moments that a mask has, of kMoments evenly over them.
uint momentIn(uint mask, uint n) {
    for (n = n * countbits(mask) / kMoments; n != 0u; --n) mask &= mask - 1u;
    return mask & (0u - mask);
}

// A surface's plane, and a pixel's two sides on it: all that a neighbour must agree with.
struct Plane {
    float3 flat;
    float ahead, x, y;
    float at, tolerance;
    float3 place;  // from the camera's origin
};
float3 placeIn(float2 px, float depth) {
    const SurfaceCamera c = g.frame->camera;
    return c.perspective != 0.0 ? depth * (c.ahead + c.across * px.x + c.down * px.y) : depth * c.ahead + c.across * px.x + c.down * px.y;
}
float along(Plane m, float2 px, float depth) {
    const float aside = m.x * px.x + m.y * px.y;
    return g.frame->camera.perspective != 0.0 ? depth * (m.ahead + aside) : depth * m.ahead + aside;
}
Plane planeOf(uint2 p, uint2 key, out float2 side) {
    const SurfaceCamera c = g.frame->camera;
    const float2 px = float2(p) + .5;
    Plane m;
    m.flat = fromOctahedral(key.y, 14);
    m.ahead = dot(c.ahead, m.flat), m.x = dot(c.across, m.flat), m.y = dot(c.down, m.flat);
    m.at = along(m, px, asfloat(key.x)), m.place = placeIn(px, asfloat(key.x));
    float3 across, down;
    sides(c, sight(c, px), asfloat(key.x), m.flat, across, down);
    side = float2(length(across), length(down));
    m.tolerance = 1.0 / (side.x * 1.5 + kBits * asfloat(key.x));
    return m;
}
// ---- what is taken by what moves -----------------------------------------------------------------------------------

// How much of a surface's half sphere the moving things can cover at most: each one's box as it is seen from there, and no
// more than its height above the surface's own horizon lets it; by how much it is to be felt.
float coveredBy(Spot s) {
    float sum = 0.0;
    for (uint k = 0; k < g.frame->boxes; ++k) {
        const MoverBox b = g.frame->box[k];
        const float3 q = float3(dot(b.row[0], float4(s.at, 1)), dot(b.row[1], float4(s.at, 1)), dot(b.row[2], float4(s.at, 1)));
        const float3 n = float3(dot(b.row[0].xyz, s.normal), dot(b.row[1].xyz, s.normal), dot(b.row[2].xyz, s.normal));
        const float up = dot(abs(n), b.half) - dot(n, q);
        if (up <= 0.0) continue;
        const float3 outside = max(abs(q) - b.half, 0.0), e = abs(q) / max(length(q), 1e-6);
        const float d2 = dot(outside, outside), area = 4.0 * (b.half.y * b.half.z * e.x + b.half.x * b.half.z * e.y + b.half.x * b.half.y * e.z);
        sum += b.felt * area / (area + 3.14159265 * d2) * saturate(up / sqrt(max(d2, 1e-8)));
    }
    return sum;
}
static const float kFelt = .1, kWhole = .3;  // from the first on it is asked for, coming in fully at the second
float felt(Spot s) { return smoothstep(kFelt, kWhole, coveredBy(s)); }

groupshared uint groupSome, groupRest;
void clearEdges(uint2 group, uint at) {
    if (at >= 4u) return;
    const uint2 b = group * 2u + uint2(at & 1u, at >> 1);
    if (all(b < blocks())) setEdge(b, 0.0);
}

#if !defined(TAKE) && !defined(KEEP)
[shader("compute")]
[numthreads(8, 8, 1)]
void csNear(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    const uint first = wordsOf(uint64_t(g.work)).x;
    group.y += first, id.y += 8u * first;
    if (at == 0u) groupSome = 0u, groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) openLists();
    if (all(id.xy < size())) {
        const int2 p = int2(id.xy);
        const Pixel x = pixelAt(p);
        bool some = false;
        if (x.count > 1u) InterlockedMax(groupRest, x.more + x.count - 1u);
        if (x.count == 0u) setLight(p, 0.0);
        for (uint k = 0; k < x.count; ++k) {
            const Surface s = surfaceIn(x, p, k);
            float4 now = s.lit ? 0.0 : kNoLight;
            if (s.lit && ofItsOwn(drawOf(s))) now = kWaitsMoving;
            else if (s.lit && coveredBy(spotOf(id.xy, s)) > kFelt) now = kWaits;
            some |= now.x < 0.0;
            setProduct(p, s.index, now, (Opens)0);
        }
        if (some) InterlockedOr(groupSome, 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    clearEdges(group.xy, at);
    if (at == 0u) {
        if (groupSome != 0u) list(kAsk, group.xy);
        if (groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
    }
}
#endif

// ---- the key views ------------------------------------------------------------------------------------------------

#ifdef TAKE
// What a key view holds of a surface: the light, times how much of the four pixels about its place there show it, by plane
// and normal; w of `seen` is that.
struct FromKey {
    float4 light;
    Opens opens;
    float found;
    bool even;     // it is a patch's
    bool unknown;  // no patch has it, and nothing else was asked
};
// The four pixels of a view about a point, and the plane that a surface must be on to be the point's.
struct Corners {
    bool some;
    int2 first, wide;
    float2 part;
    float plane;
};
Corners cornersOf(KeyPlace v, float3 at, float3 flat) {
    Corners o = {};
    const float3 way = at - v.from;
    const float depth = dot(way, v.ahead.xyz);
    const bool perspective = v.camera.perspective != 0.0;
    if (perspective && depth <= 0.0) return o;
    const float2 along = float2(dot(way, v.x.xyz), dot(way, v.y.xyz));
    const float2 px = (perspective ? along / depth : along) - .5;
    o.wide = int2(v.camera.width, v.camera.height);
    if (any(px < -.5) || any(px > float2(o.wide) - .5)) return o;
    o.some = true;
    o.first = int2(floor(px));
    o.part = px - float2(o.first);
    o.plane = dot(way, flat);
    return o;
}
struct Corner {
    int2 at;
    float share;       // 0: it is not asked
    float into, from;  // of its line of sight, along the plane's normal
};
Corner cornerOf(KeyPlace v, Corners o, uint c, float3 flat) {
    Corner q = {};
    q.at = o.first + int2(c & 1u, c >> 1);
    if (any(q.at < 0) || any(q.at >= o.wide)) return q;
    const float share = ((c & 1u) != 0u ? o.part.x : 1.0 - o.part.x) * ((c >> 1) != 0u ? o.part.y : 1.0 - o.part.y);
    if (share < .02) return q;
    const bool perspective = v.camera.perspective != 0.0;
    const float2 at = float2(q.at) + .5;
    const float3 aside = v.camera.across * at.x + v.camera.down * at.y;
    q.share = share, q.into = dot(v.camera.ahead + (perspective ? aside : 0.0), flat), q.from = perspective ? 0.0 : dot(aside, flat);
    return q;
}
// How well a surface there is the point's.
float isIt(Corner q, Corners o, uint2 key, float3 flat, float tolerance) {
    const float w = saturate(1.0 - abs(q.into * asfloat(key.x) + q.from - o.plane) * tolerance);
    return w > 0.0 && dot(fromOctahedral(key.y, 14), flat) > .9 ? w : 0.0;
}
// The same out of a cell. False: it doesn't tell of that thing.
bool fromCell(uint j, Corners all, float3 flat, float tolerance, out FromKey o) {
    From* of = (From*)g.from;
    const float2 px = float2(all.first) + all.part;
    const uint2 low = uint2(px + .5) / kCell;
    const uint2 pixel = uint2(px + .5) - low * kCell;
    const uint bit = 16u + pixel.y * kCell + pixel.x;
    KeyPatch* at = of->keyCells[j] + kPatches * (low.y * cellsOf(uint2(all.wide)).x + low.x);
    o = {};
    [ForceUnroll] for (uint k = 0; k < kPatches; ++k) {
        const KeyPatch v = at[k];
        if (v.flat == 0u) return false;
        // Where the view shows another thing the light of this one isn't known; and one a pixel behind another is another.
        if ((v.flat >> bit & 1u) == 0u || abs(all.plane - v.at) * tolerance > .5 || dot(fromOctahedral(v.flat, 8), flat) < .97) continue;
        patchAt(v, px - float2(low * kCell) - .5 * float(kCell - 1u), o.light, o.opens);
        o.found = 1.0, o.even = true;
        return true;
    }
    return false;
}
// `Quick`: by the patches alone.
FromKey fromKey<let Quick : bool>(uint j, Spot s, float tolerance) {
    From* of = (From*)g.from;
    const KeyPlace v = g.frame->key[j];
    FromKey o = {};
    const Corners all = cornersOf(v, s.at, s.flat);
    if (!all.some || fromCell(j, all, s.flat, tolerance, o)) return o;
    if (Quick) {
        o.unknown = true;
        return o;
    }
    KeyPixel* pixels = of->keyPixels[j];
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const Corner q = cornerOf(v, all, c, s.flat);
        if (q.share == 0.0) continue;
        const KeyPixel there = pixels[pixelIn(uint2(all.wide), uint2(q.at))];
        const uint n = there.k.y >> 28;
        if (n == 0u) continue;
        float w = there.k.x == 0u ? 0.0 : isIt(q, all, there.k, s.flat, tolerance);
        if (w > 0.0) {
            o.light += aroundOf(there.light) * (q.share * w), o.found += q.share * w, o.opens = plus(o.opens, opensOf(there.open), q.share * w);
            continue;
        }
        if (n == 1u) continue;
        uint* rest = of->keyRest[j];
        const uint pixels = v.camera.width * v.camera.height, more = rest[uint(q.at.y) * v.camera.width + uint(q.at.x)];
        for (uint l = 0; l + 1u < n; ++l) {
            if (more + l >= of->keyRoom[j]) break;  // the key view is lit again with more
            uint* r = rest + (pixels + 3u) / 4u * 4u + kKeptWords * (more + l);
            w = isIt(q, all, uint2(r[0], r[1]), s.flat, tolerance);
            if (w <= 0.0) continue;
            const float4 light = aroundOf(uint2(r[2], r[3]));
            if (light.w >= 0.0) o.light += light * (q.share * w), o.found += q.share * w, o.opens = plus(o.opens, opensOf(uint2(r[4], r[5])), q.share * w);
            break;
        }
    }
    return o;
}
// The same of `now`: what is taken from a still surface, or what arrives at a moving one, as kParts has it. The two may lie
// in one plane, and neither says anything of the other.
void add(inout FromKey o, float4 light, Opens opens, float share, bool moving) {
    if (light.w < 0.0 || (light.w >= kOfMoving) != moving) return;
    if (moving) light.w -= kOfMoving;
    o.light += light * share, o.found += share, o.opens = plus(o.opens, opens, share);
}
FromKey fromNow(float3 at, float3 flat, float tolerance, bool moving) {
    From* of = (From*)g.from;
    const KeyPlace v = g.frame->now;
    FromKey o = {};
    const Corners all = cornersOf(v, at, flat);
    if (!all.some) return o;
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const Corner q = cornerOf(v, all, c, flat);
        if (q.share == 0.0) continue;
        const int3 there = int3(q.at * int(of->nowBy), 0);
        const uint2 key = of->nowK.Load(there);
        const uint n = key.y >> 28;
        if (n == 0u) continue;
        float w = isIt(q, all, key, flat, tolerance);
        if (w > 0.0) {
            add(o, of->nowLight.Load(int3(q.at, 0)), opensAt(of->nowA, of->nowB, q.at), q.share * w, moving);
            continue;
        }
        if (n == 1u) continue;
        const uint more = of->nowMore.Load(there);
        for (uint l = 0; l + 1u < n; ++l) {
            if (more + l >= of->nowRoom) break;
            w = isIt(q, all, of->nowOthers[more + l].xy, flat, tolerance);
            if (w <= 0.0) continue;
            add(o, aroundOf(of->nowRest[more + l].xy), opensOf(of->nowRest[more + l].zw), q.share * w, moving);
            break;
        }
    }
    return o;
}
// Of a blurred frame's first view, whose light is of the whole shutter too: what arrives at a place that it has shown, all of it.
FromKey fromFirst(float3 at, float3 flat, float tolerance) {
    From* of = (From*)g.from;
    const KeyPlace v = g.frame->first;
    FromKey o = {};
    const Corners all = cornersOf(v, at, flat);
    if (!all.some) return o;
    const Knots knots = { of->firstKnots, uint2(v.camera.width, v.camera.height) };
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const Corner q = cornerOf(v, all, c, flat);
        if (q.share == 0.0) continue;
        const int3 there = int3(q.at, 0);
        const uint2 key = of->firstK.Load(there);
        const uint n = key.y >> 28;
        if (n == 0u) continue;
        float w = isIt(q, all, key, flat, tolerance);
        float4 light;
        Opens opens;
        if (w > 0.0) {
            if (knots.apart(q.at)) light = of->firstLight.Load(there), opens = opensAt(of->firstA, of->firstB, q.at);
            else knots.between(q.at, light, opens);
        } else {
            if (n == 1u) continue;
            const uint more = of->firstMore.Load(there);
            uint l = 0;
            for (; l + 1u < n && more + l < of->firstRoom; ++l) {
                w = isIt(q, all, of->firstOthers[more + l].xy, flat, tolerance);
                if (w > 0.0) break;
            }
            if (w <= 0.0) continue;
            light = aroundOf(of->firstRest[more + l].xy), opens = opensOf(of->firstRest[more + l].zw);
        }
        if (light.w < 0.0) continue;  // none falls on it, or none was found
        o.light += light * (q.share * w), o.found += q.share * w, o.opens = plus(o.opens, opens, q.share * w);
    }
    return o;
}
// A moving surface goes to where it was in that view.
void carried(uint draw, uint triangle, inout float3 at, inout float3 flat, inout float3 normal) {
    if (g.frame->carry == 0u) return;
    From* of = (From*)g.from;
    float4 row[3];
    if (draw < of->draws) {
        float4* its = (float4*)(after(g.frame) + g.frame->carry) + 3u * draw;
        row[0] = its[0], row[1] = its[1], row[2] = its[2];
    } else if (of->copies == nullptr || !copyCarried(of->copies, placesOf(of), copyOf(of->copies, placesOf(of), triangle), of->places.then[0], row)) {
        return;
    }
    const float3x3 turn = float3x3(row[0].xyz, row[1].xyz, row[2].xyz);
    at = mul(turn, at) + float3(row[0].w, row[1].w, row[2].w);
    // Its plane by two ways along it, which any matrix takes with it.
    const float3 a = normalize(abs(flat.z) < .7 ? cross(flat, float3(0, 0, 1)) : cross(flat, float3(1, 0, 0))), b = cross(flat, a);
    const float3 n = cross(mul(turn, a), mul(turn, b));
    if (dot(n, n) > 0.0) flat = normalize(n);
    // The inverse's transpose, without its scale.
    const float3 x = cross(row[1].xyz, row[2].xyz), y = cross(row[2].xyz, row[0].xyz), z = cross(row[0].xyz, row[1].xyz);
    const float3 to = float3(dot(x, normal), dot(y, normal), dot(z, normal)) * (dot(row[0].xyz, x) < 0.0 ? -1.0 : 1.0);
    if (dot(to, to) > 0.0) normal = normalize(to);
}

// What of an opening is left past what a moving thing takes of it. Each was rounded for itself, so where all is taken their
// difference isn't none, and a room that a moving lid closes would have a veil of its sky: what is within that is nothing.
static const float kRounded = 1.6e-3;
Opens leftOf(Opens is, Opens less) {
    const Opens o = plus(is, less, -1.0);
    return times(o, saturate(o.a.x / clamp(less.a.x, 1e-9, kRounded) - 1.0));
}
struct Taken {
    float4 light;  // kWaits: nothing has it
    Opens opens;
    bool even;     // the light about it changes evenly, for as far as a knot's reaches
    bool unknown;  // FromKey's: to be asked again, not so quickly
};
Taken takenAt<let Quick : bool>(uint2 id, Surface s) {
    SkyFrame* f = g.frame;
    Taken o = { kNoLight, (Opens)0, false, false };
    if (!s.lit) return o;
    const Spot spot = spotOf(id, s);
    if ((f->flags & kFromFirst) != 0u) {
        const uint draw = drawOf(s);
        float3 at = spot.at, flat = spot.flat, normal = s.normal;
        if (draw >> 31 != 0u) carried(draw & 0x7fffffffu, s.triangle, at, flat, normal);
        const FromKey first = fromFirst(at, flat, 1.0 / (length(spot.across) * 1.5 + spot.off));
        if (first.found > .2) {
            // What has turned since has another part of each light.
            const float3 was = openSky(normal.z);
            o.light = first.light / first.found * float4(all(normal == s.normal) ? 1.0 : openSky(s.normal.z) / max(was, 1e-3), 1.0), o.opens = times(first.opens, 1.0 / first.found);
            return o;
        }
    }
    float4 taken = 0.0;  // from a still surface; or a moving one's whole light
    Opens less = (Opens)0;
    bool done = false;
    if ((f->flags & kMoved) != 0u) {
        const uint draw = drawOf(s);
        done = ofItsOwn(draw);
        float3 at = spot.at, flat = spot.flat, normal = s.normal;
        if (done) carried(draw & 0x7fffffffu, s.triangle, at, flat, normal);
        const FromKey now = fromNow(at, flat, 1.0 / (length(spot.across) * 1.5 * float(((From*)g.from)->nowBy) + spot.off), done);
        if (now.found > .2) {
            taken = now.light / now.found * float4(openSky(s.normal.z), 1.0), less = times(now.opens, 1.0 / now.found);
        } else if (done || coveredBy(spot) > kFelt) {
            o.light = kWaits;
            return o;
        }
    }
    if (done) {
        o.light = taken, o.opens = less;
    } else if ((f->flags & kOpen) != 0u) {
        o.even = !any(taken > 0.0);
        o.light = max(float4(openSky(s.normal.z), 1.0) - taken, 0.0), o.opens = leftOf(allOpen(1.0), less);
    } else {
        FromKey a = {}, b = {};
        if (f->keys != 0u) {
            const float larger = max(float(f->camera.width) / float(f->key[0].camera.width), 1.0);
            const float tolerance = 1.0 / (length(spot.across) * 1.5 * larger + spot.off);
            a = fromKey<Quick>(0u, spot, tolerance);
            if (f->keys > 1u) b = fromKey<Quick>(1u, spot, tolerance);
        }
        // The two tell of one light, which stands still: where one alone tells of it at once, that is enough.
        const bool first = a.found > .2, second = b.found > .2;
        o.light = kWaits, o.unknown = (a.unknown || b.unknown) && !first && !second;
        if (!first && !second) return o;
        const float ca = first ? saturate((a.found - .2) * 4.0 + .001) * (1.0 - f->weight) : 0.0, cb = second ? saturate((b.found - .2) * 4.0 + .001) * f->weight : 0.0;
        const float t = !second ? 0.0 : !first ? 1.0 : cb / (ca + cb);
        const float u = (1.0 - t) / max(a.found, 1e-6), v = t / max(b.found, 1e-6);
        o.even = (!first || a.even) && (!second || b.even) && !any(taken > 0.0);
        o.light = max(a.light * u + b.light * v - taken, 0.0), o.opens = leftOf(plus(times(a.opens, u), b.opens, v), less);
    }
    return o;
}

// csKnots looks light up at the knots (Knots), and csApart finds the pixels that are not between four of their own surface,
// or lie where the light changes unevenly from a knot to the next. Those, and the surfaces behind a pixel's first, are listed
// and look for themselves in csMissing. Both ask the key views' patches alone, and list what those don't tell: csKnotsLeft
// and csLeft then read the views themselves, which costs many times as much a place.
//   work: the head of what csMissing leaves, a dispatch's arguments and how many (the knots' is in `own`); a knot's surface,
//   k's first word and its second with what it is in the four upper bits, or 0: nothing; then the pixels that look for
//   themselves, and what is left of the knots, then of those: pixel, or knot, and surface, 8 bytes each
static const uint kKnot = 1u, kKnotOwn = 2u, kKnotEven = 4u;  // the second: its light is of its own (ofItsOwn); Taken::even
uint* leftHead(bool knots) { return knots ? g.own + kKnotsLeft : (uint*)g.work; }
uint2* knotAt(uint2 k) { return (uint2*)g.work + 2u + k.y * knotsOf().count().x + k.x; }
uint2* missing() {
    const uint2 n = knotsOf().count();
    return (uint2*)g.work + 2u + n.x * n.y;
}
uint2* left() { return missing() + size().x * size().y + g.frame->room; }
void leave(bool knots, uint2 what) {
    uint* head = leftHead(knots);
    uint o;
    InterlockedAdd(head[3], 1u, o);
    if ((o & 63u) == 0u) {
        InterlockedAdd(head[0], 1u);
        head[1] = head[2] = 1u;
    }
    left()[o] = what;
}
uint knotOf(Surface s) { return kKnot | ((g.frame->flags & kMoved) != 0u && ofItsOwn(drawOf(s)) ? kKnotOwn : 0u); }
void knot<let Quick : bool>(uint2 at) {
    const uint2 p = at * kKnotsApart;
    uint4* to = knotted() + knotsOf().first() + at.y * knotsOf().count().x + at.x;
    if (Quick) *to = 0u, *knotAt(at) = 0u;
    const Pixel x = pixelAt(int2(p));
    if (x.count == 0u) return;
    const Surface s = surfaceIn(x, int2(p), 0u);
    if (!s.lit) return;
    const Taken t = takenAt<Quick>(p, s);
    if (Quick && t.unknown) leave(true, uint2(at.x | at.y << 16, 0u));
    if (t.light.x < 0.0) return;
    *to = uint4(packAround(t.light), packOpens(t.opens));
    *knotAt(at) = uint2(x.first.x, x.first.y & 0xfffffffu | (knotOf(s) | (t.even ? kKnotEven : 0u)) << 28);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csKnots(uint3 id : SV_DispatchThreadID) {
    id.y += 8u * g.part.x;
    if (all(id.xy < knotsOf().count())) knot<true>(id.xy);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csKnotsLeft(uint3 id : SV_DispatchThreadID) {
    id.x += 64u * g.part.x;
    if (id.x >= leftHead(true)[3]) return;
    const uint at = left()[id.x].x;
    knot<false>(uint2(at & 0xffffu, at >> 16));
}
// The nine knots about a group, by their rows; and of each of its four cells the plane, where its knots are of one flat thing.
groupshared uint2 groupKnot[9];
struct Between {
    float3 plane;  // what of a point's depth, and of its pixel each way, is along the plane's normal (Plane)
    float at, tolerance;
    uint flat;     // the normal's 28 bits; 0: there is no one plane
};
groupshared Between groupBetween[4];
groupshared uint groupApart[2], groupFine, groupMany, groupFirst;
// How far off a plane, times its tolerance, another place of the same surface may lie, which has turned by so much since: what
// stands a little lower or higher than what is about it, as a kerb between a road and its verge, is another surface, though it is
// thinner than the knots are apart and all of them agree.
float nearIn(float turned) { return .25 + 2.5 * turned; }
// Whether the four knots about a pixel are its own surface's. `is`: what they are to be, or 0: all are alike.
bool betweenOwn(uint2 id, uint2 lane, uint2 first, uint is) {
    const uint2 low = lane / kKnotsApart, part = lane - low * kKnotsApart;
    float2 side;
    const Plane m = planeOf(id, first, side);
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const uint2 on = uint2(c & 1u, c >> 1), at = low + on;
        if (any(on > part)) continue;  // it counts for nothing there
        const uint2 k = groupKnot[at.y * 3u + at.x];
        if (k.y == 0u || (is != 0u && (k.y >> 28 & 3u) != is)) return false;
        const float3 flat = fromOctahedral(k.y, 14);
        if (abs(along(m, float2(id - part + on * kKnotsApart) + .5, asfloat(k.x)) - m.at) * m.tolerance > nearIn(length(flat - m.flat)) || dot(flat, m.flat) < .98) return false;
    }
    return true;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csApart(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    group.y += g.part.x, id.y += 8u * g.part.x;
    if (at == 0u) groupRest = groupFine = groupMany = groupApart[0] = groupApart[1] = 0u;
    const uint2 n = knotsOf().count();
    if (at < 9u) {
        const uint2 k = group.xy * 2u + uint2(at % 3u, at / 3u);
        groupKnot[at] = any(k >= n) ? 0u : *knotAt(k);
    }
    GroupMemoryBarrierWithGroupSync();
    if (at < 4u) {
        const uint2 corner = uint2(at & 1u, at >> 1), low = group.xy * 2u + corner;
        const uint2 one = groupKnot[corner.y * 3u + corner.x];
        float4 least = 1e6, most = -1e6;
        bool even = true, flat = one.y != 0u;
        float2 side;
        const Plane m = planeOf(low * kKnotsApart, one, side);
        [ForceUnroll] for (uint c = 0; c < 4; ++c) {
            const uint2 on = uint2(c & 1u, c >> 1), k = groupKnot[(corner.y + on.y) * 3u + corner.x + on.x];
            if (k.y == 0u) {
                flat = false;
                continue;
            }
            even = even && (k.y >> 28 & kKnotEven) != 0u;
            flat = flat && (k.y ^ one.y) << 2 == 0u && abs(along(m, float2((low + on) * kKnotsApart) + .5, asfloat(k.x)) - m.at) * m.tolerance < nearIn(0.0);
            const float4 v = aroundOf(knotsOf().knot(low + on).xy);
            least = min(least, v), most = max(most, v);
        }
        if (!even && any(most - least > g.frame->fine)) InterlockedOr(groupFine, 1u << at);
        const Between o = { float3(m.ahead, m.x, m.y), m.at, m.tolerance, flat ? one.y : 0u };
        groupBetween[at] = o;
    }
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) {
        openLists();
        g.own[kMissing + 1u] = g.own[kMissing + 2u] = 1u;
        *(uint4**)(g.lists + kKnotsAt) = knotted();
    }
    uint from = 0u, count = 0u, its = 0u;  // the first of the pixel's surfaces that look for themselves, and their place in the list
    if (all(id.xy < size())) {
        const int2 p = int2(id.xy);
        const uint2 first = g.k.Load(int3(p, 0));
        count = first.y >> 28;
        if (count != 0u) {
            const uint cell = lane.x >> 2 | (lane.y >> 2) << 1;
            const bool moved = (g.frame->flags & kMoved) != 0u;
            // Where nothing moves a knot is as good as another.
            const uint is = moved ? knotOf(unpackSurface(first, g.s.Load(int3(p, 0)), kFirstSurface)) : 0u;
            bool between = (groupFine >> cell & 1u) == 0u;
            if (between) {
                const Between of = groupBetween[cell];
                const float2 px = float2(p) + .5;
                const float aside = of.plane.y * px.x + of.plane.z * px.y, depth = asfloat(first.x);
                const float there = g.frame->camera.perspective != 0.0 ? depth * (of.plane.x + aside) : depth * of.plane.x + aside;
                between = of.flat != 0u && (of.flat ^ first.y) << 4 == 0u && (is == 0u || (of.flat >> 28 & 3u) == is) && abs(there - of.at) * of.tolerance < nearIn(0.0);
                if (!between) between = betweenOwn(id.xy, lane.xy, first, is);
            }
            if (between) {
                from = 1u;
            } else {
                InterlockedOr(groupApart[lane.y >> 2], 1u << (lane.x | (lane.y & 3u) << 3));
                if (!isLit(g.s.Load(int3(p, 0)))) setProduct(p, kFirstSurface, kNoLight, (Opens)0), from = 1u;
            }
            if (count > 1u) InterlockedMax(groupRest, g.more.Load(int3(p, 0)) + count - 1u);
        }
    }
    if (from < count) InterlockedAdd(groupMany, count - from, its);
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u) {
        ((uint2*)knotted())[group.y * tilesOf().x + group.x] = uint2(groupApart[0], groupApart[1]);
        if (groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
        uint o = 0u;
        if (groupMany != 0u) {
            InterlockedAdd(g.own[kMissing + 3u], groupMany, o);
            InterlockedMax(g.own[kMissing], (o + groupMany + 63u) / 64u);
        }
        groupFirst = o;
    }
    clearEdges(group.xy, at);
    GroupMemoryBarrierWithGroupSync();
    for (uint k = from; k < count; ++k) missing()[groupFirst + its + k - from] = uint2(id.x | id.y << 16, k);
}
void look<let Quick : bool>(uint2 what) {
    const uint2 px = uint2(what.x & 0xffffu, what.x >> 16);
    const Surface s = surfaceIn(pixelAt(int2(px)), int2(px), what.y);
    const Taken t = takenAt<Quick>(px, s);
    if (Quick && t.unknown) {
        leave(false, what);
        return;
    }
    setProduct(int2(px), s.index, t.light, t.opens);
    if (t.light.x >= 0.0) return;
    // Its tile asks. The first to say so lists it, by a mark in one of its edges, which the asking writes.
    const uint2 tile = px / 8u;
    uint before;
    InterlockedOr(g.edge[tile.y * 2u * blocks().x + tile.x * 2u], 1u, before);
    if (before == 0u) list(kAsk, tile);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csMissing(uint3 id : SV_DispatchThreadID) {
    id.x += 64u * g.part.x;
    if (id.x < g.own[kMissing + 3u]) look<true>(missing()[id.x]);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csLeft(uint3 id : SV_DispatchThreadID) {
    id.x += 64u * g.part.x;
    if (id.x < leftHead(false)[3]) look<false>(left()[id.x]);
}
#else

// ---- rays ---------------------------------------------------------------------------------------------------------

enum Ask : uint { All, Moved, Fresh };

// A pixel's place among the directions: in its block of 4 x 4 by quarters, and which of four blocks.
uint shareOf(uint2 p) {
    const uint block = (p.x & 1u | (p.y & 1u) << 1) | (p.x >> 1 & 1u | (p.y >> 1 & 1u) << 1) << 2;
    return block + 16u * (p.x >> 2 & 1u | (p.y >> 2 & 1u) << 1);
}

#ifndef KEEP
#ifdef GLASS
// The translucent layers on a way: the four nearest in their order, and those past them as one that stands where its first
// does. Of layers in one place the lesser is first, so that all of it is the same in whichever order the structure gives them.
struct Layers {
    float at[4], restAt;
    uint take[4], rest, count;  // `rest`: only of those within the reach
    uint all;                   // what the sky loses: a sum of whole numbers
};
Layers noLayers() {
    Layers l;
    [ForceUnroll] for (uint k = 0; k < 4; ++k) l.at[k] = 1e9, l.take[k] = 0u;
    l.restAt = 1e9, l.rest = l.count = l.all = 0u;
    return l;
}
#endif
// The nearest thing that blocks a way, and what the translucent ones before it let through. Nothing: `far` stays.
struct Met {
#ifdef GLASS
    Layers layers;
#endif
    float through, far;
    float fill;  // what comes of a fill: of each thing on the way what it leaves, as much as it is seen from the surface
    float near;  // the first thing of either sort: how sharp an edge it can cast
    bool blocked;
};
RayDesc rayOf(float3 from, float3 way, float end) {
    RayDesc r;
    r.Origin = from;
    r.Direction = way;
    r.TMin = 0.0;
    r.TMax = end;
    return r;
}
#ifdef GLASS
// What a candidate takes. Rays that share an answer are about a ninth of a radian apart: 256 over the half sphere.
uint takes(uint draw, uint triangle, float2 corner, float3 at, float3x4 placed, float t) {
    const uint word = after(g.frame)[g.frame->through + draw];
    return imaged(word) ? takenAt(uint64_t(g.frame), word, triangle, corner, at, placed, .11 * t) : word;
}
void add(inout Layers l, float t, uint take, float reach) {
    ++l.count, l.all = min(l.all + take, kTakesAll);
    [ForceUnroll] for (uint k = 0; k < 4; ++k)
        if (t < l.at[k] || (t == l.at[k] && take < l.take[k])) {
            const float u = l.at[k];
            const uint other = l.take[k];
            l.at[k] = t, l.take[k] = take, t = u, take = other;
        }
    if (t < kNoMore * reach) l.restAt = min(l.restAt, t), l.rest = min(l.rest + take, kTakesAll);
}
// Whether a way comes by what is translucent at all, before `end`.
bool nearGlass(float3 from, float3 way, float end) {
    const float3 slope = select(abs(way) < 1e-12, float3(1e-12), way);
    const float3 a = (g.frame->glassLo - from) / slope, b = (g.frame->glassHi - from) / slope, near = min(a, b), beyond = max(a, b);
    return max(max(near.x, near.y), max(near.z, 0.0)) <= min(min(beyond.x, beyond.y), min(beyond.z, end));
}
// Those before `end`.
Layers layersTo(CastScene scene, uint mask, float3 from, float3 way, float end, float reach) {
    Layers l = noLayers();
    RayQuery<RAY_FLAG_CULL_OPAQUE> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, mask, rayOf(from, way, end));
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && q.CandidateTriangleRayT() < end) {
            const float t = q.CandidateTriangleRayT();
            const uint take = takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + t * q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), t);
            if (take != 0u) add(l, t, take, reach);
        }
    return l;
}
#endif
#ifdef GLASS
static const bool kSolid = true;  // the translucent are asked by themselves
#else
static const bool kSolid = false;
#endif
#include "leaves.slang"
#ifdef GLASS
// What the layers before `far` let through of the sky and of a fill, of which what is behind them leaves so much.
void letPast(Layers l, float reach, inout Met o) {
    float seen = 1.0, fill = 0.0;
    uint took = l.count > 4u ? l.all : 0u;
    for (uint k = 0; k < 4u; ++k) {
        if (l.at[k] >= o.far) break;
        if (l.count <= 4u) took = min(took + l.take[k], kTakesAll);
        fill += seen * (1.0 - lets(l.take[k])) * leaves(l.at[k], reach), seen *= lets(l.take[k]);
    }
    if (l.restAt < o.far) fill += seen * (1.0 - lets(l.rest)) * leaves(l.restAt, reach), seen *= lets(l.rest);
    o.fill = fill + seen * o.fill, o.through = lets(took);
}
#endif
// How far a way is asked: without a sky no further than a fill counts.
float farthest() { return noSky() ? kNoMore * g.frame->reach : 1e6; }
// All of it in one traversal.
Met meetAtOnce(CastScene scene, uint mask, float3 from, float3 way) {
    const RayDesc r = rayOf(from, way, farthest());
    Met o;
    o.through = 1.0, o.far = 1e9, o.near = 1e9;
    const float reach = g.frame->reach;
#ifdef GLASS
    // Layers count only before what blocks, which is known last: a few wait for it, and past those the way is asked again.
    Layers l = noLayers();
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, mask, r);
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            const float t = q.CandidateTriangleRayT();
            const uint take = takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + t * q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), t);
            if (take == 0u) continue;
            if (take >= kTakesAll) {  // it blocks, as a wall does
                q.CommitNonOpaqueTriangleHit();
                continue;
            }
            add(l, t, take, reach);
            o.near = min(o.near, t);
        }
#else
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, mask, r);
    q.Proceed();
#endif
    o.blocked = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    if (o.blocked) o.far = q.CommittedRayT(), o.near = min(o.near, o.far);
    o.fill = leaves(o.far, reach);
#ifdef GLASS
    if (l.count > 4u) l = layersTo(scene, mask, from, way, o.far, reach);
    letPast(l, reach, o);
    o.layers = l;
#endif
    return o;
}
// What is opaque first, by an intersector, which is a Mac's faster way (rays/nearest.slang); then the translucent before it,
// one by one, where the way comes by any. An RTX card takes 3 to 11 % longer over a sky by this than by one traversal.
Met meetInTwo(CastScene scene, uint mask, float3 from, float3 way) {
    const RayDesc r = rayOf(from, way, farthest());
    Met o;
    o.through = 1.0, o.far = 1e9, o.near = 1e9;
    const float reach = g.frame->reach;
    const float met = nearest<false, kSolid>(scene, r, mask);
    o.blocked = met >= 0.0;
    if (o.blocked) o.far = met;
#ifdef GLASS
    Layers l = noLayers();
    bool shut = false;
    if (nearGlass(from, way, o.far)) {
        RayQuery<RAY_FLAG_CULL_OPAQUE> q;
        q.TraceRayInline(scene, RAY_FLAG_NONE, mask, rayOf(from, way, o.blocked ? met : r.TMax));
        while (q.Proceed()) {
            if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
            const float t = q.CandidateTriangleRayT();
            const uint take = takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + q.CandidateTriangleRayT() * q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), t);
            if (take == 0u) continue;
            if (take >= kTakesAll) {  // it blocks, as a wall does
                q.CommitNonOpaqueTriangleHit();
                continue;
            }
            add(l, t, take, reach);
            o.near = min(o.near, t);
        }
        shut = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
        if (shut) o.blocked = true, o.far = q.CommittedRayT();
    }
#endif
    if (o.blocked) o.near = min(o.near, o.far);
    o.fill = leaves(o.far, reach);
#ifdef GLASS
    if (shut && l.count > 4u) l = layersTo(scene, mask, from, way, o.far, reach);  // some may stand behind what is shut
    letPast(l, reach, o);
    o.layers = l;
#endif
    return o;
}
Met meet(CastScene scene, uint mask, float3 from, float3 way) {
    __target_switch {
    case metal: return meetInTwo(scene, mask, from, way);
    default: return meetAtOnce(scene, mask, from, way);
    }
}
#ifdef GLASS
// What stands in a way is what stands still there and what moves there: the layers of the one between those of the other.
Met joinedOf(CastScene scene, uint mask, Met still, Met moving, float3 from, float3 way) {
    if (still.layers.count + moving.layers.count > 4u) return meet(scene, mask, from, way);
    Met o = still.far <= moving.far ? still : moving;
    o.near = min(still.near, moving.near), o.fill = leaves(o.far, g.frame->reach);
    for (uint k = 0; k < moving.layers.count; ++k) add(still.layers, moving.layers.at[k], moving.layers.take[k], g.frame->reach);
    letPast(still.layers, g.frame->reach, o);
    return o;
}
Met joined(CastScene scene, uint mask, Met still, Met moving, float3 from, float3 way) {
    __target_switch {
    case metal: return joinedOf(scene, mask, still, moving, from, way);
    default: return meet(scene, mask, from, way);
    }
}
#endif

struct Rays {
    Found sum;
    Opens under;       // of the ways under the triangle's own plane, of which nothing is said
    float2 wide, met;  // how near what is in the way stands (nearness), summed; and how many
};
float3 bands(float up) { return up < 0.0 ? float3(0, 0, 1) : float3(up, 1.0 - up, 0); }
float skyPast(Met m) { return noSky() ? 1.0 : m.blocked ? 0.0 : m.through; }
// How a distance goes into the mean over a block's rays that says how wide neighbours may share. A plain mean follows the
// far things, and a wall's shade at its foot is then spread as wide as the far trees'; the mean of 1 / sqrt follows the near.
float nearness(float d) { return rsqrt(max(d, 1e-4)); }
void ask(Ask whose, bool moving, Spot s, float3x3 axes, float2 turn, SkyPoint a, uint mask, inout Rays o) {
    const float3 about = float3(a.way.x * turn.x - a.way.y * turn.y, a.way.x * turn.y + a.way.y * turn.x, a.way.z), way = mul(about, axes);
    const Opens says = opensAlong(about);
    // Under the triangle's own plane there is only the surface itself. Where a smooth normal leans out, that is no shade.
    if (dot(way, s.flat) <= 0.0) {
        o.under = plus(o.under, says, a.weight);
        return;
    }
    const float3 from = s.start(float2(a.x, a.y));
    const float3 band = bands(way.z);
    const float reach = g.frame->reach;
    o.sum.asked += band, o.sum.whole += 1.0;
    if (whose == Ask::Moved && !moving) {
        const Met m = meet(g.moving, mask, from, way);
        if (!m.blocked && m.through >= 1.0) return;
        Met still;
        still.through = still.fill = 1.0, still.far = still.near = 1e9, still.blocked = false;
#ifdef GLASS
        still.layers = noLayers();
#endif
        if ((g.frame->flags & kOpen) == 0u) still = meet(g.still, mask, from, way);
#ifdef GLASS
        const Met both = joined(g.scene, mask, still, m, from, way);
#else
        const Met both = still.far <= m.far ? still : m;
#endif
        const float sky = skyPast(still) - skyPast(both), fill = still.fill - both.fill;
        if (sky <= 0.0 && fill <= 0.0) return;
        o.sum.out += band * max(sky, 0.0), o.sum.free += max(fill, 0.0), o.sum.opens = plus(o.sum.opens, says, a.weight * max(noSky() ? fill : sky, 0.0));
        o.wide += float2(noSky() ? 0.0 : nearness(m.near), nearness(min(m.near, kNoMore * reach))), o.met += float2(noSky() ? 0.0 : 1.0, 1.0);
        return;
    }
    const Met m = meet(g.scene, mask, from, way);
    o.sum.out += band * skyPast(m), o.sum.free += m.fill, o.sum.opens = plus(o.sum.opens, says, a.weight * (noSky() ? m.fill : skyPast(m)));
    if (m.near < 1e9) {
        o.wide += float2(noSky() ? 0.0 : nearness(m.near), m.near < kNoMore * reach ? nearness(m.near) : 0.0);
        o.met += float2(noSky() ? 0.0 : 1.0, m.near < kNoMore * reach ? 1.0 : 0.0);
    }
}
Rays rayed(Ask whose, bool moving, Spot s, uint draw, uint first, uint count, float2 turn = float2(1, 0)) {
    const float3x3 axes = openFrame(s.normal);
    Rays o = {};
    const bool over = (g.frame->flags & kOverShutter) != 0u;
    const uint mover = over ? moverOf(draw) : 0u;
    for (uint q = 0; q < count; ++q) {
        const SkyPoint a = g.frame->point[(first + q) % kPoints];
        const uint mask = !over ? g.frame->mask : mover == kShapes ? momentIn(g.frame->mask, a.moment) : 1u << a.moment;
        if (mover != 0u && mover != kShapes) {
            const Spot then = spotThen(s, mover, a.moment);
            ask(whose, moving, then, openFrame(then.normal), turn, a, mask, o);
        } else {
            ask(whose, moving, s, axes, turn, a, mask, o);
        }
    }
    const float each = whose == Ask::Moved && !moving ? felt(s) : 1.0, asked = o.sum.asked.x + o.sum.asked.y + o.sum.asked.z;
    // Those under the plane are as open as the others are.
    if (asked > 0.0) o.sum.opens = plus(o.sum.opens, o.under, noSky() ? o.sum.free / o.sum.whole : (o.sum.out.x + o.sum.out.y + o.sum.out.z) / asked);
    o.sum.opens = times(o.sum.opens, each / float(count));
    o.sum.out *= each / float(count), o.sum.free *= each / float(count), o.sum.asked /= float(count), o.sum.whole /= float(count);
    return o;
}

groupshared float2 groupLow[64], groupHigh[64], groupWide[64], groupMet[64];
groupshared bool groupLone[64];

// How much of the light gets to it, for the sky and for a fill: what an edge is told by.
float2 openness(Found v) {
    return float2(v.out.x + v.out.y + v.out.z, v.free) / max(float2(v.asked.x + v.asked.y + v.asked.z, v.whole), 1e-3);
}

// A key view's tiles ask about directions turned about the normal, each of 4 x 4 by another angle, and csAcrossFar and
// csDownFar put them together. What light comes through a small opening far off is else found by a few of the 256 directions
// alone, by more or fewer of them from place to place.
float2 turnOf(uint2 tile) {
    const uint k = tile.x & 1u | (tile.y & 1u) << 1 | (tile.x & 2u) << 1 | (tile.y & 2u) << 2;
    const float a = 6.28318531 * frac(float(k) * .618034);
    return float2(cos(a), sin(a));
}

// How much of the widest window that `alone` looks in is a surface's own, by itself and whatever stands how near. One that has
// less than kLone of it shares with nobody (a blade of grass, a twig, a thread): the rays that others would share are not asked
// for it, and it is marked as one that asks for itself, and that has nothing to lend.
static const float kLone = .5;
float ownPart(uint2 id, uint2 key) {
    float2 side;
    const Plane m = planeOf(id, key, side);
    float part = 1.0;
    [ForceUnroll] for (uint axis = 0; axis < 2; ++axis) {
        const int2 way = axis == 0u ? int2(1, 0) : int2(0, 1);
        float sum = 2.0;
        for (int t = -2; t <= 2; ++t) {
            const int2 q = int2(id) + way * t;
            if (t == 0 || any(q < 0) || any(q >= int2(size()))) continue;
            uint index;
            float w;
            if (matching(m, q, index, w)) sum += abs(t) == 1 ? 2.0 * w : w;
        }
        part *= sum / 8.0;
    }
    return part;
}
Found loneMark() {
    Found o = (Found)0;
    o.goes = 3u;
    return o;
}
bool isLoneMark(Found v) { return v.goes == 3u && v.whole == 0.0; }

void askTile<let W : Ask>(uint2 tile, uint2 lane, uint at) {
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint2 id = tile * 8u + lane;
    if (W == Ask::All && all(id == 0u)) openLists();
    float2 low = 1.0, high = 0.0, wide = 0.0, met = 0.0;
    bool lone = false;
    if (all(id < size())) {
        const int2 p = int2(id);
        const Pixel x = pixelAt(p);
        const uint share = shareOf(id);
        if (W == Ask::All && x.count > 1u) InterlockedMax(groupRest, x.more + x.count - 1u);
        for (uint k = 0; k < x.count; ++k) {
            const Surface s = surfaceIn(x, p, k);
            if (!roomFor(s.index)) continue;
            if (W != Ask::All) {
                const float4 has = productAt(p, s.index);
                if (has.x >= 0.0) {
                    if (!s.lit) continue;
                    const float2 v = float2(has.x + has.y + has.z, has.w);
                    low = min(low, v), high = max(high, v);
                    continue;
                }
            }
            if (W != Ask::All && s.lit && ownPart(id, keyIn(x, k)) < kLone) {
                keepFound(workAt(p, s.index), loneMark());
                lone = true;
                continue;
            }
            Rays r = {};
            if (s.lit) r = rayed(W, W == Ask::Moved && ofItsOwn(drawOf(s)), spotOf(id, s), W == Ask::All ? 0u : drawOf(s), share * g.frame->rays, g.frame->rays, W == Ask::All ? turnOf(tile) : float2(1, 0));
            keepFound(workAt(p, s.index), r.sum);
            if (!s.lit) continue;
            const float2 v = openness(r.sum);
            low = min(low, v), high = max(high, v);
            wide += r.wide, met += r.met;
        }
    }
    groupLow[at] = low, groupHigh[at] = high, groupWide[at] = wide, groupMet[at] = met, groupLone[at] = lone;
    GroupMemoryBarrierWithGroupSync();
    if (W == Ask::All && at == 0u && groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
    if (at >= 4u) return;
    const uint2 quarter = uint2(at & 1u, at >> 1);
    low = 1.0, high = 0.0, wide = 0.0, met = 0.0, lone = false;
    for (uint y = 0; y < 4; ++y)
        for (uint x = 0; x < 4; ++x) {
            const uint q = quarter.x * 4u + x + (quarter.y * 4u + y) * 8u;
            low = min(low, groupLow[q]), high = max(high, groupHigh[q]);
            wide += groupWide[q], met += groupMet[q], lone = lone || groupLone[q];
        }
    const uint2 b = tile * 2u + quarter;
    const float2 off = select(met > 0.0, max(met * met / max(wide * wide, 1e-12), 1e-4), float2(0.0));
    float2 edge = select(high - low > 2e-3, off, -off);
    if (lone && !any(edge > 0.0)) edge = kLoneEdge;
    if (all(b < blocks())) setEdge(b, edge);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAskAll(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { askTile<Ask::All>(group.xy + uint2(0u, g.openB.x), lane.xy, at); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csAskMoved(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    if (inList(group.x, kAsk, g.openB)) askTile<Ask::Moved>(tileAt(kAsk, group.x), lane.xy, at);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAskFresh(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    if (inList(group.x, kAsk, g.openB)) askTile<Ask::Fresh>(tileAt(kAsk, group.x), lane.xy, at);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csEdges(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= tilesOf())) return;
    const int2 b = int2(id.xy) * 2, last = int2(blocks()) - 1;
    bool here = false, near = false;
    for (int y = -3; y <= 4; ++y)
        for (int x = -1; x <= 2; ++x)
            if (any(edgeAt(clamp(b + int2(x, y), 0, last)) > 0.0)) {
                near = true;
                if (y >= -1 && y <= 2) here = true;
            }
    if (here) list(kEdge, id.xy);
    if (near) list(kNear, id.xy);
}
#endif  // KEEP

// ---- the filter ---------------------------------------------------------------------------------------------------

// Between the four blocks about a pixel, of those that have an edge.
float2 wideNear(int2 p) {
    const int2 t = (p - 2) >> 2, last = int2(blocks()) - 1;
    float2 sum = 0.0, all = 0.0;
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x) {
            const int2 q = clamp(t + int2(x, y), 0, last);
            const float2 d = 1.0 - abs((float2(p) + .5) / 4.0 - (float2(q) + .5));
            const float2 v = edgeAt(q), w = max(d.x * d.y, 1e-3) * select(v > 0.0 && v < kLoneEdge, float2(1.0), float2(0.0));
            sum += v * w, all += w;
        }
    return sum / max(all, 1e-6);
}

// Whether that is this surface too, and how well: its point within a pixel and a half of the plane that lies between both, their
// normals within some 25 degrees. By its own plane alone each facet of a round thing would share with itself only, and its
// shade come in one step a facet.
float alike(Plane m, int2 p, uint2 key) {
    const float3 flat = fromOctahedral(key.y, 14);
    if (dot(flat, m.flat) <= .9) return 0.0;
    return saturate(1.0 - abs(dot(placeIn(float2(p) + .5, asfloat(key.x)) - m.place, m.flat + flat)) * .5 * m.tolerance);
}
// Which of a neighbour's surfaces is this one, and how well. None: false.
bool matching(Plane m, int2 p, out uint index, out float weight) {
    const uint2 first = g.k.Load(texel(p));
    const uint n = first.y >> 28;
    index = kFirstSurface;
    weight = 0.0;
    if (n == 0u) return false;
    weight = alike(m, p, first);
    if (weight > 0.0) return true;
    if (n == 1u) return false;
    const uint more = g.more.Load(texel(p));
    for (uint j = 0; j + 1u < n; ++j) {
        const uint2 key = g.others[more + j].xy;
        weight = alike(m, p, key);
        index = more + j;
        if (weight > 0.0) return true;
    }
    return false;
}

// 1 2 2 2 1 along a line; 1 2 1 or less where the things in the way are near, 1 2 2 2 2 2 2 2 1 where they are far.
struct Reach { float2 three, five, nine; };
Reach reachOf(float2 wide, float side) {
    const float2 x = wide / side;
    Reach r = { saturate(x - .5), saturate(x * .5 - 1.0), saturate(x * .125 - 1.0) };
    return r;
}
float2 weightAt(Reach r, int a) {
    return a == 1 ? r.three * (1.0 + r.five) : a == 2 ? r.five * (1.0 + r.nine) : a == 3 ? 2.0 * r.nine : r.nine;
}

#ifndef KEEP
// What a neighbour lends to a surface of which the product says `asks` overhead: its rays, or what it has already as if they
// had found that, of `open`, which the one that asks would have with nothing in the way; with `Whole` its Opens too. False: nothing. What is taken from
// a still surface and what arrives at a moving one are two things.
bool lent<let Whole : bool>(bool all, int2 p, uint index, float asks, float3 open, bool between, out Found o) {
    o = (Found)0;
    if (!all) {
        const float4 has = productAt(p, index);
        if (has.w < 0.0 || (has.x == kWaitsMoving.x) != (asks == kWaitsMoving.x)) return false;
        if (has.x >= 0.0) {
            o.out = has.xyz, o.free = has.w, o.asked = open, o.whole = 1.0, o.goes = 3u;
            if (Whole) o.opens = productOpens(p, index);
            return true;
        }
    }
    if (!roomFor(index)) return false;
    const uint at = between ? betweenAt(p, index) : workAt(p, index);
    o = unpackFound(g.work[at]);
    if (Whole) o.opens = worked(g.work[besides() + at]);
    return o.whole > 0.0;
}
float opensBy(float2 f) { return noSky() ? f.y : f.x; }  // Opens is shared as what it is told of is
// Below 0: it waits for rays.
float asksIn(bool all, int2 p, uint index) {
    if (!roomFor(index)) return 0.0;
    if (all) return kWaits.x;
    if (index == kFirstSurface && isBetween(p)) return 0.0;
    return index == kFirstSurface ? lightAt(p).x : aroundOf(g.rest[index].xy).x;
}
float3 openAt(bool all, Pixel x, int2 p, uint k) { return all ? 0.0 : openSky(surfaceIn(x, p, k).normal.z); }

static const float kFull = .8;   // of the filter's window along a line pair: under it a surface asks for itself
static const uint kCalm = 16u;   // rays that all agree are enough to ask no more

// `goes`: Found's.
static const uint kListedLone = 16u;
void askForItself(bool all, uint2 id, uint k, uint goes, bool lone) {
    uint o;
    InterlockedAdd(g.own[kOwnCount], 1u, o);
    if (o >= g.frame->list) return;
    if ((o & 63u) == 0u) InterlockedAdd(g.own[kBandSizes + 4u * min(o / (all ? kBand : kFrameBand), (all ? kBands : kFrameBands) - 1u)], 1u);
    g.own[kOwnHead + 2u * o] = id.x | id.y << 16;
    g.own[kOwnHead + 2u * o + 1u] = k | goes << 2 | (lone ? kListedLone : 0u);
}

void alone(bool all, uint2 id) {
    if (any(id >= size())) return;
    const int2 p = int2(id);
    const float2 wide = wideNear(p);
    const Pixel x = pixelAt(p);
    for (uint k = 0; k < x.count; ++k) {
        const uint own = indexIn(x, k);
        const float asks = asksIn(all, p, own);
        if (asks >= 0.0) continue;
        const Found its = unpackFound(g.work[workAt(p, own)]);
        if (isLoneMark(its)) {
            askForItself(all, id, k, 3u, true);
            continue;
        }
        if (!any(wide > 0.0)) continue;
        const float3 open = openAt(all, x, p, k);
        const uint2 key = keyIn(x, k);
        float2 side;
        const Plane m = planeOf(id, key, side);
        float2 low = openness(its), high = low, cover = 1.0, part[2];
        uint many = 1u;
        [ForceUnroll] for (uint axis = 0; axis < 2; ++axis) {
            const int2 way = axis == 0u ? int2(1, 0) : int2(0, 1);
            Reach r = reachOf(wide, side[axis]);
            r.nine = 0.0;
            float2 sum = 2.0;
            for (int t = -2; t <= 2; ++t) {
                const int2 q = p + way * t;
                if (t == 0 || any(q < 0) || any(q >= int2(size()))) continue;
                uint index;
                float w;
                if (!matching(m, q, index, w)) continue;
                Found of;
                if (!lent<false>(all, q, index, asks, open, false, of)) continue;
                const float2 v = openness(of);
                low = min(low, v), high = max(high, v);
                ++many;
                sum += w * weightAt(r, abs(t));
            }
            part[axis] = sum / 8.0;
            cover *= part[axis];
        }
        bool2 lone = cover < kFull && wide > 0.0;
        if (many * g.frame->rays >= kCalm) lone = lone && high - low > 2e-3;
        if (!any(lone)) continue;
        // A floor seen flat has its neighbours along its rows, a leg along its columns: it goes on sharing that way.
        const bool row = ::all(part[0] >= .9 || !lone), column = ::all(part[1] >= .9 || !lone);
        askForItself(all, id, k, row ? 1u : column ? 2u : 3u, false);
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAloneAll(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    if (inList(group.x, kEdge, g.openB)) alone(true, tileAt(kEdge, group.x) * 8u + lane.xy);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAlone(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    if (inList(group.x, kEdge, g.openB)) alone(false, tileAt(kEdge, group.x) * 8u + lane.xy);
}

// Those that share on hold four sets of directions between them, the others all the same one: others would leave a pattern.
void own<let W : Ask>(uint id) {
    id += 64u * g.openB.x + uint(uint64_t(g.edge)) * (W == Ask::All ? kBand : kFrameBand);
    if (id >= min(g.own[kOwnCount], g.frame->list)) return;
    const uint at = g.own[kOwnHead + 2u * id], what = g.own[kOwnHead + 2u * id + 1u];
    const uint2 px = uint2(at & 0xffffu, at >> 16);
    const int2 p = int2(px);
    const bool lone = (what & kListedLone) != 0u;
    const uint goes = what >> 2 & 3u, set = goes == 1u ? px.x & 3u : goes == 2u ? px.y & 3u : 0u;
    const Surface s = surfaceIn(pixelAt(p), p, what & 3u);
    if (!s.lit) return;
    Rays r = rayed(W, W == Ask::Moved && ofItsOwn(drawOf(s)), spotOf(px, s), W == Ask::All ? 0u : drawOf(s), 16u * set, g.frame->own);
    r.sum.goes = goes;
    keepFound(workAt(p, s.index), r.sum);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnAll(uint3 id : SV_DispatchThreadID) { own<Ask::All>(id.x); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnMoved(uint3 id : SV_DispatchThreadID) { own<Ask::Moved>(id.x); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnFresh(uint3 id : SV_DispatchThreadID) { own<Ask::Fresh>(id.x); }

void gather(bool all, bool down, uint group, uint2 lane) {
    if (!inList(group, down ? kEdge : kNear, all ? g.openB : wordsOf(uint64_t(g.own)))) return;
    const uint2 id = tileAt(down ? kEdge : kNear, group) * 8u + lane;
    if (any(id >= size())) return;
    const int2 p = int2(id), way = down ? int2(0, 1) : int2(1, 0);
    const float2 wide = wideNear(p);
    const bool edge = any(wide > 0.0);
    const Pixel x = pixelAt(p);
    for (uint k = 0; k < x.count; ++k) {
        const uint index = indexIn(x, k);
        const float asks = asksIn(all, p, index);
        if (asks >= 0.0) continue;
        const uint2 key = keyIn(x, k);
        Found kept = foundAt(down ? betweenAt(p, index) : workAt(p, index));
        if (edge && kept.goes != 3u && kept.goes != (down ? 1u : 2u)) {
            float2 side;
            const Plane m = planeOf(id, key, side);
            const Reach r = reachOf(wide, down ? side.y : side.x);
            const float3 open = openAt(all, x, p, k);
            const int far = any(r.nine > 0.0) ? 4 : any(r.five > 0.0) ? 2 : 1;
            float3 out = kept.out * 2.0, asked = kept.asked * 2.0;
            float2 free = float2(kept.free, kept.whole) * 2.0;
            float2 sum = 2.0;
            Opens opens = times(kept.opens, 2.0);
            for (int t = -far; t <= far; ++t) {
                const int2 q = p + way * t;
                if (t == 0 || any(q < 0) || any(q >= int2(size()))) continue;
                uint near;
                float w;
                if (!matching(m, q, near, w)) continue;
                const float2 f = w * weightAt(r, abs(t));
                Found v;
                if (!lent<true>(all, q, near, asks, open, down, v)) continue;
                out += v.out * f.x, asked += v.asked * f.x, free += float2(v.free, v.whole) * f.y;
                sum += f, opens = plus(opens, v.opens, opensBy(f));
            }
            kept.opens = times(opens, 1.0 / opensBy(sum));
            kept.out = out / sum.x, kept.asked = asked / sum.x, kept.free = free.x / sum.y, kept.whole = free.y / sum.y;
        }
        keepFound(down ? workAt(p, index) : betweenAt(p, index), kept);
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAcrossAll(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { gather(true, false, group.x, lane.xy); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csAcross(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { gather(false, false, group.x, lane.xy); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csDownAll(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { gather(true, true, group.x, lane.xy); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csDown(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { gather(false, true, group.x, lane.xy); }

// The last two of a key view's: along a flat thing about which nothing is near, as much of it again at 8 and at 16 pixels
// each way, where what is in the way stands 32 and 64 pixels off and more, there and here.
float2 openAbout(int2 p) {
    const float2 v = abs(edgeAt(p >> 2));
    return select(v > 0.0, v, float2(1e6));
}
void gatherFar(bool down, uint2 id) {
    if (any(id >= size())) return;
    const int2 p = int2(id), way = down ? int2(0, 8) : int2(8, 0);
    const float2 here = openAbout(p);
    const Pixel x = pixelAt(p);
    for (uint k = 0; k < x.count; ++k) {
        const uint index = indexIn(x, k);
        if (!roomFor(index)) continue;
        Found kept = foundAt(down ? betweenAt(p, index) : workAt(p, index));
        float2 side;
        const Plane m = planeOf(id, keyIn(x, k), side);
        const float each = 1.0 / (32.0 * (down ? side.y : side.x));
        if (kept.goes == 0u && kept.whole > 0.0 && any(here * each > 1.0)) {
            float3 out = kept.out * 2.0, asked = kept.asked * 2.0;
            float2 free = float2(kept.free, kept.whole) * 2.0, sum = 2.0;
            Opens opens = times(kept.opens, 2.0);
            for (int t = -2; t <= 2; ++t) {
                const int2 q = p + way * t;
                if (t == 0 || any(q < 0) || any(q >= int2(size()))) continue;
                const float2 wide = min(here, openAbout(q)) * each;
                float2 f = abs(t) == 1 ? 2.0 * saturate(wide - 1.0) : saturate(.5 * wide - 1.0);
                if (!any(f > 0.0)) continue;
                uint near;
                float w;
                Found v;
                if (!matching(m, q, near, w) || !lent<true>(true, q, near, kWaits.x, 0.0, down, v)) continue;
                f *= w;
                out += v.out * f.x, asked += v.asked * f.x, free += float2(v.free, v.whole) * f.y;
                sum += f, opens = plus(opens, v.opens, opensBy(f));
            }
            kept.opens = times(opens, 1.0 / opensBy(sum));
            kept.out = out / sum.x, kept.asked = asked / sum.x, kept.free = free.x / sum.y, kept.whole = free.y / sum.y;
        }
        keepFound(down ? workAt(p, index) : betweenAt(p, index), kept);
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAcrossFar(uint3 id : SV_DispatchThreadID) { gatherFar(false, id.xy + uint2(0u, 8u * g.openB.x)); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csDownFar(uint3 id : SV_DispatchThreadID) { gatherFar(true, id.xy + uint2(0u, 8u * g.openB.x)); }
#endif  // KEEP

// ---- the product --------------------------------------------------------------------------------------------------

// What an open surface gets of each light, by the part of the rays towards it that got out: exact in the open and where all
// is dark, whatever few directions were asked. A light that few or no rays went to follows the others.
float4 settled(Found v, float up) {
    const float all = v.asked.x + v.asked.y + v.asked.z, out = v.out.x + v.out.y + v.out.z;
    if (all <= 0.0) return 0.0;
    const float k = 1.0 / 1024.0;
    const float3 part = saturate((v.out + k * out) / (v.asked + k * all));
    return float4((g.frame->flags & kParts) != 0u ? part : openSky(up) * part, saturate(v.free / max(v.whole, 1e-3)));
}
// Its Opens likewise: with all but nothing in the way as open as it can be, and with all in it nothing.
Opens settledOpens(Found v) {
    const float open = saturate(noSky() ? v.free / max(v.whole, 1e-3) : (v.out.x + v.out.y + v.out.z) / max(v.asked.x + v.asked.y + v.asked.z, 1e-6)), t = saturate(open * 25.0 - 24.0);
    return plus(times(v.opens, 1.0 - t), allOpen(open), t);
}
void settle(uint2 id) {
    if (any(id >= size())) return;
    const int2 p = int2(id);
    const Pixel x = pixelAt(p);
#ifdef KEEP
    // It is written below where light falls on the first surface.
    KeyPixel* kept = g.pixels + pixelIn(size(), id);
    kept->k = uint2(0u, x.count > 1u ? x.count << 28 : 0u);
    const uint pixels = size().x * size().y;
    if (x.count > 1u) g.keptRest[uint(p.y) * size().x + uint(p.x)] = x.more;
#endif
    for (uint k = 0; k < x.count; ++k) {
        const Surface s = surfaceIn(x, p, k);
        if (!roomFor(s.index)) continue;
#ifdef KEEP
        const float asks = kWaits.x;
#else
        if (k == 0u && isBetween(p)) continue;
        const float asks = (k == 0u ? lightBack(p) : aroundOf(g.rest[s.index].xy)).x;
        if (asks >= 0.0) continue;
#endif
        const Found found = foundAt(workAt(p, s.index));
        float4 light = s.lit ? settled(found, s.normal.z) : kNoLight;
        Opens opens = (Opens)0;
        if (s.lit) opens = settledOpens(found);
        if (asks == kWaitsMoving.x) light.w += kOfMoving;
#ifdef KEEP
        if (k == 0u) {
            const KeyPixel is = { x.first, packAround(light), packOpens(opens) };
            if (s.lit) *kept = is;
        } else {
            const uint2 a = keyIn(x, k), b = packAround(light), c = packOpens(opens);
            uint* to = g.keptRest + (pixels + 3u) / 4u * 4u + kKeptWords * s.index;
            to[0] = a.x, to[1] = a.y & 0xfffffffu, to[2] = b.x, to[3] = b.y, to[4] = c.x, to[5] = c.y;
        }
#else
        setProduct(p, s.index, light, opens);
#endif
    }
}
#ifdef KEEP
[shader("compute")]
[numthreads(8, 8, 1)]
void csKeep(uint3 id : SV_DispatchThreadID) { settle(id.xy + uint2(0u, 8u * g.part.x)); }

// What a patch may leave out of the light, of its most in the cell: so much at a pixel, and so much by the mean square; and of
// where the surface is open, of which a pixel's rays tell more roughly. What is left out so is grain for the most part, and a
// patch then nearer to what is there than its pixels are.
// Of a strip that is narrower than a cell, a patch of a few pixels says too little: read again between them it is wrong by all of
// the light where that ends at the strip's side (the groove round classroom's window frame).
static const uint kPixelsAtLeast = 8u;
static const float kAtOne = .08, kAtAll = .02, kOpenAtOne = .3, kOpenAtAll = .1, kLeast = .0005;
[shader("compute")]
[numthreads(8, 8, 1)]
void csCells(uint3 id : SV_DispatchThreadID) {
    id.y += 8u * g.part.x;
    const uint2 n = cellsOf(size());
    if (any(id.xy >= n)) return;
    KeyPatch* to = g.cells + kPatches * (id.y * n.x + id.x);
    [ForceUnroll] for (uint k = 0; k < kPatches; ++k) to[k].flat = 0u;
    const int2 low = int2(id.xy * kCell);
    KeyPixel* pixel = g.pixels + pixelIn(size(), uint2(low));  // of a cell in their order
    // From the middle outwards: a patch lies about the pixel that it begins with.
    static const uint kOrder[16] = { 5, 6, 9, 10, 4, 1, 2, 7, 11, 14, 13, 8, 0, 3, 15, 12 };
    uint free = 0u, told = 0u;
    for (uint i = 0; i < 16u; ++i) {
        const int2 p = low + int2(i & 3u, i >> 2);
        if (any(p >= int2(size()))) continue;
        if (pixel[i].k.x != 0u) free |= 1u << i;
    }
    for (uint i = 0; i < 16u && free != 0u && told < kPatches; ++i) {
        if ((free >> kOrder[i] & 1u) == 0u) continue;
        const int2 first = low + int2(kOrder[i] & 3u, kOrder[i] >> 2);
        const uint2 seed = pixel[kOrder[i]].k;
        float2 side;
        const Plane m = planeOf(uint2(first), seed, side);
        // The line through its pixels' light with the least squares, which leans less where few of them say how.
        uint its = 0u;
        float4 sum = 0.0, sumX = 0.0, sumY = 0.0, most = 0.0;
        Opens opens = (Opens)0;
        float3 xs = float3(0, 0, 0);          // 1, x, y
        float3 xx = float3(1.0, 1.0, 0.0);    // xx, yy, xy
        for (uint q = 0; q < 16u; ++q) {
            if ((free >> q & 1u) == 0u) continue;
            const int2 p = low + int2(q & 3u, q >> 2);
            const KeyPixel is = pixel[q];
            if (abs(along(m, float2(p) + .5, asfloat(is.k.x)) - m.at) * m.tolerance > .5 || dot(fromOctahedral(is.k.y, 14), m.flat) < .98) continue;
            its |= 1u << q;
            const float2 at = float2(q & 3u, q >> 2) - 1.5;
            const float4 light = aroundOf(is.light);
            sum += light, sumX += light * at.x, sumY += light * at.y, most = max(most, light);
            opens = plus(opens, opensOf(is.open), 1.0);
            xs += float3(1.0, at), xx += float3(at.x * at.x, at.y * at.y, at.x * at.y);
        }
        free &= ~its;
        if (countbits(its) < kPixelsAtLeast) continue;
        const float each = 1.0 / xs.x;
        const float2 mean = xs.yz * each;
        const float3 about = xx - xs.x * float3(mean.x * mean.x, mean.y * mean.y, mean.x * mean.y);
        const float4 byX = sumX - sum * mean.x, byY = sumY - sum * mean.y;
        const float over = 1.0 / (about.x * about.y - about.z * about.z);
        const float4 dx = (byX * about.y - byY * about.z) * over, dy = (byY * about.x - byX * about.z) * over;
        const float4 middle = max(sum * each - dx * mean.x - dy * mean.y, 0.0);
        KeyPatch v;
        v.flat = octahedral(m.flat, 8) | its << 16, v.at = m.at;
        v.light = packAround(middle), v.more = uint2(stepBytes(middle, dx), stepBytes(middle, dy));
        // Its Opens in the middle: what they are at the mean of its pixels, by the light.
        const float lies = middle.x + middle.y + middle.z + 1e-4, has = (sum.x + sum.y + sum.z) * each + 1e-4;
        opens = times(opens, each * min(lies / has, 4.0));
        v.open = packOpens(opens);
        // What it says, as it is read, against what there is.
        float4 squares = 0.0;
        float openSquares = 0.0;
        const float4 least = kAtOne * most + kLeast;
        bool good = true;
        for (uint q = 0; q < 16u && good; ++q) {
            if ((its >> q & 1u) == 0u) continue;
            float4 light;
            Opens said;
            patchAt(v, float2(q & 3u, q >> 2) - 1.5, light, said);
            const float4 off = light - aroundOf(pixel[q].light);
            squares += off * off;
            const Opens is = opensOf(pixel[q].open);
            const float open = kOpenAtOne * is.a.x + 4.0 * kLeast;
            const float4 offA = said.a - is.a, offB = said.b - is.b;
            openSquares += dot(offA, offA) + dot(offB, offB);
            good = !any(abs(off) > least) && !any(abs(offA) > open) && !any(abs(offB) > open);
        }
        if (!good || any(squares * each > pow(kAtAll * most + kLeast, 2.0)) || sqrt(openSquares * each / 8.0) > kOpenAtAll * opens.a.x + 4.0 * kLeast) continue;
        // Of a thing that ends in the cell a row may be all that says how the light goes on: it must hold for the next one too.
        for (int q = 0; q < 36 && good && its != 0xffffu; ++q) {
            const int2 at = int2(q % 6, q / 6) - 1, p = low + at;
            if (all(at >= 0 && at < int(kCell)) || any(p < 0) || any(p >= int2(size()))) continue;
            const KeyPixel is = g.pixels[pixelIn(size(), uint2(p))];
            const uint2 k = is.k;
            if (k.x == 0u || abs(along(m, float2(p) + .5, asfloat(k.x)) - m.at) * m.tolerance > .5 || dot(fromOctahedral(k.y, 14), m.flat) < .98) continue;
            float4 light;
            Opens said;
            patchAt(v, float2(at) - 1.5, light, said);
            good = !any(abs(light - aroundOf(is.light)) > 2.0 * least);
        }
        if (good) to[told++] = v;
    }
}
#else
[shader("compute")]
[numthreads(8, 8, 1)]
void csSettle(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    if (inList(group.x, kAsk, wordsOf(uint64_t(g.own)))) settle(tileAt(kAsk, group.x) * 8u + lane.xy);
}
#endif
#endif  // TAKE
