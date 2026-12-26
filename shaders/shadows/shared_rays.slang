// How much of up to three lamps arrives at each surface of each pixel, by rays that neighbours share (shadows.h says what
// goes in and comes out; perf/tools/shadows has the study, its numbers and what was tried and left out).
//
// A lamp is asked at 64 points. A pixel asks a few of them, its neighbours in a block of 4 x 4 the others, and a small
// filter along the surface puts them together; where an edge is wide it reaches over four blocks, whose 256 points are all
// different. The pattern repeats every 8 pixels and is the same in every frame, so nothing here reads another frame and
// nothing boils.
//
//   csFirst   one ray a surface and lamp, over the whole picture; each 4 x 4's word of which lamps some ray reached and some
//             missed
//             Or, by the frame's word (kBySome of `sheer`), in three kernels: csSome has one pixel in 2 x 2 ask, and the others on
//             its plane take what it found; csLacking lists the tiles where that isn't enough, by what those rays found in them and
//             about them; and csLacked has all of such a tile's others ask. What follows can't tell the difference there
//   csThrough what is translucent takes of those rays, in the tiles where one of them met any
//   csNeed    the tiles of 8 x 8 where first rays near by disagree
//   csRest    the other rays there, and how wide the edges are, by 4 x 4
//   csEdges   the tiles near an edge; and a second list one step taller, for the pass across that feeds the pass down
//   csAlone   the surfaces that too few neighbours lie on, or whose edge is too narrow to share. It only lists: writing
//             here would make the answer hang on which thread came first
//   csOwn     their own rays
//   csAcross, csDown   the filter
//
// A kernel that asks what something translucent takes (GLASS) holds a third more registers in every pixel, whatever that
// pixel meets, and fewer threads run at once. So those rays have kernels of their own, csThrough and a second csRest and
// csOwn, over lists of the tiles where a first ray met it, there or in a block of 4 x 4 beside. All else asks what is opaque.
//
// Rules, each of which cost a day in the study. A neighbour belongs by its plane and normal, never by depth. An edge's width
// is learned by 4 x 4 and not by pixel: one whose own rays all pass knows no width and would stay a bright dot. The first
// of a pixel's points turns from pixel to pixel, since those in a row visit the lamp's quarters in turn.
import palladion.gpu.push;
#include "../tier1/half16.slang"
#include "trace.slang"

struct Push<Lights, Edges> {
    ShadowFrame* frame;
    uint* tiles;   // five lists of tiles: kTileHead words, their dispatches' arguments first, and then the lists one after
                   // another. Of a second view the words alone
    uint* own;     // the surfaces that ask for themselves: kOwnHead words, then two words a surface, from the front those that
                   // ask what is opaque alone and from the back those that ask what is translucent too
    uint* rest;    // of a pixel's other surfaces, by Surface::index: the light
    [MayBeNullIn("csOwn")]  // of a second view
    uint* spare;   // of the same: the light between the two passes of the filter, and what `width` is of a first; two words each.
                   // And after those csClear's
    uint4* others;  // Surfaces::rest
    // Textures, as a pass has them: to read alone, or to write.
    Lights light;    // the lamps' shares
    Lights between;  // the same between the filter's two passes; where rays are asked, the product of engine.copies (trace.slang)
    Lights width;    // of the edge that the first ray met, by lamp; from csOwn on, of one that asked, the lamps it asked
    Lights seen;     // by 4 x 4: what its first rays found, ten bits a lamp (packSeen)
    Edges edge;     // by 4 x 4: the edges' mean width, metres on the receiver, by lamp
    CastScene glass;  // what casts and is translucent, apart, where anything is
    CastScene scene;  // what is opaque
    DescriptorHandle<Texture2D<uint2>> k;  // and these three with `others`, the view's Surfaces
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
[[vk::push_constant]] ConstantBuffer<Push<uint2, uint2>> g;

// Where a device holds one dispatch to some milliseconds (a Mac's), a pass is several, each of some rows of tiles or of some
// groups of its list. Where such a part begins stands in the handle of a texture that the pass has none of (Step::part of
// cpp/render/shadows/src/node.cpp); and beside it 1 where the groups are not the list's own number (rays/parts.h), so that some have
// nothing to do.
uint firstRow() { return g.edge.x; }  // csFirst's
bool inList(inout uint group, uint which, uint2 part) {
    group += part.x;
    return part.y == 0u || group < g.tiles[4u * which];
}

// The words of a handle are a texture as the pass has it. In Metal no words are one: there the block once more has them as
// what they are, and any may be read as one to write.
[[vk::push_constant]] ConstantBuffer<Push<DescriptorHandle<RWTexture2D<uint>>, DescriptorHandle<RWTexture2D<float4>>>> gMetal;
[ForceInline] T load<T : ITexelElement>(uint2 words, DescriptorHandle<RWTexture2D<T>> texture, int2 p) {
    __target_switch {
    case metal: return texture.Load(p);
    default: return DescriptorHandle<Texture2D<T>>(words).Load(int3(p, 0));
    }
}
[ForceInline] T loadBack<T : ITexelElement>(uint2 words, DescriptorHandle<RWTexture2D<T>> texture, int2 p) {  // where the pass writes it too
    __target_switch {
    case metal: return texture.Load(p);
    default: return DescriptorHandle<RWTexture2D<T>>(words).Load(p);
    }
}
[ForceInline] void store<T : ITexelElement>(uint2 words, DescriptorHandle<RWTexture2D<T>> texture, int2 p, T v) {
    __target_switch {
    case metal: texture.Store(p, v); return;
    default: DescriptorHandle<RWTexture2D<T>>(words).Store(p, v); return;
    }
}
#define read(what, p) load(g.what, gMetal.what, p)
#define readBack(what, p) loadBack(g.what, gMetal.what, p)
#define write(what, p, v) store(g.what, gMetal.what, p, v)
float3 edgeAt(int2 b) { return read(edge, b).xyz; }
void setEdge(int2 b, float3 v) { write(edge, b, float4(v, 0.0)); }
#ifdef MOVES
uint* copies() { return (uint*)(uint64_t(g.between.x) | uint64_t(g.between.y) << 32); }
#endif

static const uint kNeed = 0u, kEdge = 1u, kNear = 2u, kNeedThrough = 3u, kThrough = 4u, kLacks = 5u;  // the lists, their arguments 4 words each
uint2 size() { return uint2(g.frame->camera.width, g.frame->camera.height); }
uint2 blocks() { return (size() + 3u) / 4u; }
uint2 tilesOf() { return (size() + 7u) / 8u; }
uint tileList(uint which) { return kTileHead + which * tilesOf().x * tilesOf().y; }

// Three shares in ten bits each. In the upper two, what csOwn leaves: 0 a surface that shares; else it has asked some lamps
// for itself (`width` says which), and of those 1 shares on along its row, 2 along its column, 3 with nobody.
uint packLight(float3 v, uint along = 0u) {
    const uint3 u = uint3(saturate(v) * 1023.0 + 0.5);
    return u.x | u.y << 10 | u.z << 20 | along << 30;
}
float3 lightOf(uint w) { return float3(w & 1023u, w >> 10 & 1023u, w >> 20 & 1023u) * (1.0 / 1023.0); }
// Three widths as the upper bits of halves, ten each; more than none stays so.
uint packWidth(float3 w) {
    const uint3 h = uint3(f2h(w.x), f2h(w.y), f2h(w.z)) >> 5;
    const uint3 u = select(w > 0.0, max(h, uint3(1u)), uint3(0u));
    return u.x | u.y << 10 | u.z << 20;
}
float3 widthOf(uint w) { return float3(h2f((w & 1023u) << 5), h2f((w >> 10 & 1023u) << 5), h2f((w >> 20 & 1023u) << 5)); }
// And from csRest on, in the same place and form, how much light each lamp's rays of a surface stand for: what neighbours'
// shares are put together by. Two rays to the dim side of a near lamp say less of it than two to its bright side, and a plain
// mean of the shares made shadows there lighter than they are. A lamp that the surface has asked for itself has none.
static const uint kWeighs = 1u << 30;
static const uint kTaken = 1u << 31;  // the first ray's word: it is another pixel's, whose plane the surface lies on
static const float kUnknown = 1e-9;  // packed as the least that is more than none, 2e-6
// `none`: of a surface that has no such word, or a lamp that has no weight there.
float3 weighs(uint w, float3 none) {
    const float3 v = widthOf(w);
    return select((w & kWeighs) != 0u && v > 2e-6, v, none);
}

// A pixel's surfaces: the first by one load, the others only where there are more.
struct Pixel {
    uint2 first;
    uint count, more;
};
Pixel pixelAt(int2 p) {
    Pixel o;
    o.first = g.k.Load(int3(p, 0));
    o.count = o.first.y >> 28;
    o.more = o.count > 1u ? g.more.Load(int3(p, 0)) : 0u;
    return o;
}
uint indexIn(Pixel x, uint k) { return k == 0u ? kFirstSurface : x.more + k - 1u; }
uint2 keyIn(Pixel x, uint k) { return k == 0u ? x.first : g.others[x.more + k - 1u].xy; }
Surface surfaceIn(Pixel x, int2 p, uint k) {
    if (k == 0u) return unpackSurface(x.first, g.s.Load(int3(p, 0)), kFirstSurface);
    const uint4 r = g.others[x.more + k - 1u];
    return unpackSurface(r.xy, r.zw, x.more + k - 1u);
}
// What is kept for a surface: a texel of its pixel's first, a record of another's; past the room, nothing.
bool roomFor(uint index) { return index < g.frame->room; }
uint otherLight(uint index) { return roomFor(index) ? g.rest[index] : ~0u; }
uint keptLight(int2 p, uint index) { return index == kFirstSurface ? read(light, p) : otherLight(index); }
uint ownLight(int2 p, uint index) { return index == kFirstSurface ? readBack(light, p) : otherLight(index); }
void keepLight(int2 p, uint index, uint v) {
    if (index == kFirstSurface) write(light, p, v);
    else if (roomFor(index)) g.rest[index] = v;
}
uint keptBetween(int2 p, uint index) { return index == kFirstSurface ? read(between, p) : roomFor(index) ? g.spare[2u * index] : ~0u; }
void keepBetween(int2 p, uint index, uint v) {
    if (index == kFirstSurface) write(between, p, v);
    else if (roomFor(index)) g.spare[2u * index] = v;
}

// A pixel's place among the points: in its block of 4 x 4 by quarters, and which of four blocks.
uint shareOf(uint2 p) {
    const uint block = (p.x & 1u | (p.y & 1u) << 1) | (p.x >> 1 & 1u | (p.y >> 1 & 1u) << 1) << 2;
    return block + 16u * (p.x >> 2 & 1u | (p.y >> 2 & 1u) << 1);
}
// The most rays of a pixel. A block's 64 points: each pixel's first two are of the first 32, which are even by themselves.
static const uint kEach = 4u;
uint pointOf(uint share, uint ray) { return 64u * (share >> 4) + 32u * (ray >> 1) + 2u * (share & 15u) + (ray & 1u); }
// Of two or four rays: with one, every pixel's would be of the same half of the lamp (kRays).
uint firstOf(uint share, uint rays) { return (share ^ share >> 2) & (rays - 1u); }

// What a 4 x 4's first rays found of a lamp: the one share that all of them did, 0 to kSame - 1; that they differ; or that
// none was asked. Behind glass, too, most of a picture finds one share everywhere, and needs no more.
static const uint kSame = 1021u, kDiffer = 1022u, kNone = 1023u;
uint packSeen(float low, float high) { return low > high ? kNone : high - low > 2e-3 ? kDiffer : min(uint(low * float(kSame - 1u) + .5), kSame - 1u); }

// What the glass on its first ray lets by of each lamp's light, for a surface of a tile where some ray met glass: in `spare`, after the others'.
uint letsAt(int2 p, uint index) { return 2u * g.frame->room + (index == kFirstSurface ? uint(p.y) * size().x + uint(p.x) : size().x * size().y + index); }
float3 letsPast(int2 p, uint index, bool some) { return some && (index == kFirstSurface || roomFor(index)) ? lightOf(g.spare[letsAt(p, index)]) : float3(1.0); }

groupshared uint groupRest, groupThrough;
static const uint kSeenThrough = 1u << 30;  // in `seen`, of each block of a tile: some first ray of the tile met what is translucent
groupshared float3 groupLow[64], groupHigh[64], groupWidth[64], groupMet[64];

uint inQuarter(uint2 quarter, uint q) { return quarter.x * 4u + (q & 3u) + (quarter.y * 4u + (q >> 2)) * 8u; }
void lowHigh(uint2 quarter, out float3 low, out float3 high) {
    low = 1.0, high = 0.0;
    for (uint q = 0; q < 16; ++q) low = min(low, groupLow[inQuarter(quarter, q)]), high = max(high, groupHigh[inQuarter(quarter, q)]);
}

// A tile, and where it matters the lamps that it is listed for: 14, 14 and 3 bits; and one bit that a list has for itself.
void list(uint which, uint2 tile, uint lamps = 0u) {
    uint o;
    InterlockedAdd(g.tiles[4u * which], 1u, o);
    g.tiles[tileList(which) + o] = tile.x | tile.y << 14 | lamps << 28;
}
bool markedAt(uint which, uint group) { return g.tiles[tileList(which) + group] >> 31 != 0u; }
uint2 tileAt(uint which, uint group, out uint lamps) {
    const uint t = g.tiles[tileList(which) + group];
    lamps = t >> 28 & 7u;
    return uint2(t & 0x3fffu, t >> 14 & 0x3fffu);
}
uint2 tileAt(uint which, uint group) {
    uint lamps;
    return tileAt(which, group, lamps);
}

// The word of each of a tile's four blocks, by what its surfaces' first rays found. Kernels end with it.
void setSeen(uint2 tile, uint at, float3 low, float3 high, uint mark) {
    groupLow[at] = low, groupHigh[at] = high;
    GroupMemoryBarrierWithGroupSync();
    if (at >= 4u) return;
    const uint2 quarter = uint2(at & 1u, at >> 1), b = tile * 2u + quarter;
    lowHigh(quarter, low, high);
    if (all(b < blocks())) write(seen, int2(b), packSeen(low.x, high.x) | packSeen(low.y, high.y) << 10 | packSeen(low.z, high.z) << 20 | mark);
}
void keepWord(int2 p, uint index, uint word) {
    if (index == kFirstSurface) write(width, p, word);
    else if (roomFor(index)) g.spare[2u * index + 1u] = word;
}
void keepWidth(int2 p, uint index, float3 width) { keepWord(p, index, packWidth(width)); }
#ifndef GLASS
[shader("compute")]
[numthreads(8, 8, 1)]
void csFirst(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    group.y += firstRow(), id.y += 8u * firstRow();
    if (at == 0u) groupRest = 0u, groupThrough = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) {
        [ForceUnroll] for (uint k = 0; k < 5; ++k) g.tiles[4u * k + 1u] = g.tiles[4u * k + 2u] = 1u;
        g.own[1] = g.own[2] = g.own[kOwnThrough + 1u] = g.own[kOwnThrough + 2u] = 1u;
        g.own[kOwnGiven] = g.frame->list, g.own[kOwnGiven + 1u] = g.frame->room;
    }
    float3 low = 1.0, high = 0.0;  // of nothing: low > high
    ShadowFrame* f = g.frame;
    if (all(id.xy < size())) {
        const int2 p = int2(id.xy);
        const Pixel x = pixelAt(p);
        if (x.count > 1u) InterlockedMax(groupRest, x.more + x.count - 1u);
        const uint share = shareOf(id.xy), k0 = pointOf(share, firstOf(share, f->rays));
        if (x.count == 0u) write(light, p, packLight(1.0)), write(width, p, 0u);
        bool through = false;
        for (uint k = 0; k < x.count; ++k) {
            const Surface s = surfaceIn(x, p, k);
            float3 light = 1.0, width = 0.0;
            if (s.lit) {
                const Spot spot = spotOf(f, id.xy, s);
                const uint mine = lightsOf(f, s.triangle);
                for (uint j = 0; j < f->lamps; ++j) {
                    if (!everFaces(f, j, spot)) continue;
                    Asked o = {};
                    ask<Asks::Both, true, true>(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, k0), o);
                    through = through || o.glass;
                    // All but a sliver of the lamp is under the horizon: it gives nothing that shows, and to look closer
                    // there would cost a quarter more rays of their own.
                    if (o.sent <= 0.0) continue;
                    light[j] = o.arrived / o.sent;
                    width[j] = o.width;
                    if ((mine >> j & 1u) != 0u) low[j] = min(low[j], light[j]), high[j] = max(high[j], light[j]);
                }
            }
            keepLight(p, s.index, packLight(light));
            keepWidth(p, s.index, width);
        }
        if (through) InterlockedOr(groupThrough, 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u) {
        if (groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
        if (groupThrough != 0u) list(kThrough, group.xy);
    }
    setSeen(group.xy, at, low, high, groupThrough != 0u ? kSeenThrough : 0u);
}
// Of a surface's first ray to each lamp: what arrives, and how wide the edge is that it met.
struct FirstRays { float3 light, width; bool through; };
FirstRays firstRays(uint2 id, Surface s, inout float3 low, inout float3 high) {
    ShadowFrame* f = g.frame;
    FirstRays r = { float3(1.0), float3(0.0), false };
    if (!s.lit) return r;
    const uint share = shareOf(id), k0 = pointOf(share, firstOf(share, f->rays));
    const Spot spot = spotOf(f, id, s);
    const uint mine = lightsOf(f, s.triangle);
    for (uint j = 0; j < f->lamps; ++j) {
        if (!everFaces(f, j, spot)) continue;
        Asked o = {};
        ask<Asks::Both, true, true>(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, k0), o);
        r.through = r.through || o.glass;
        if (o.sent <= 0.0) continue;
        r.light[j] = o.arrived / o.sent, r.width[j] = o.width;
        if ((mine >> j & 1u) != 0u) low[j] = min(low[j], r.light[j]), high[j] = max(high[j], r.light[j]);
    }
    return r;
}
// Which pixel of a 2 x 2 asks: it turns from one to the next, so that every row and column of a tile has two.
uint2 asksOf(uint2 quad) { return uint2(quad.y & 1u, quad.x & 1u); }
groupshared uint groupThroughs;
// A group is 16 x 16 pixels, a thread a 2 x 2: all of a wave's threads send a ray at once.
[shader("compute")]
[numthreads(8, 8, 1)]
void csSome(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (at == 0u) groupRest = 0u, groupThroughs = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) {
        [ForceUnroll] for (uint k = 0; k < 6; ++k) g.tiles[4u * k + 1u] = g.tiles[4u * k + 2u] = 1u;
        g.own[1] = g.own[2] = g.own[kOwnThrough + 1u] = g.own[kOwnThrough + 2u] = 1u;
        g.own[kOwnGiven] = g.frame->list, g.own[kOwnGiven + 1u] = g.frame->room;
    }
    float3 low = 1.0, high = 0.0;
    const SurfaceCamera c = g.frame->camera;
    Surface of = {};
    FirstRays its = {};
    float3 ways = 0.0;  // the plane's normal by the camera's ways
    float lies = 0.0, near = 0.0;
    bool some = false, through = false;
    const uint2 first = asksOf(id.xy);
    for (uint n = 0; n < 4; ++n) {
        const uint2 pixel = id.xy * 2u + (first ^ uint2(n & 1u, n >> 1));
        if (any(pixel >= size())) continue;
        const int2 p = int2(pixel);
        const Pixel x = pixelAt(p);
        if (x.count > 1u) InterlockedMax(groupRest, x.more + x.count - 1u);
        if (x.count == 0u) write(light, p, packLight(1.0)), write(width, p, 0u);
        for (uint k = 0; k < x.count; ++k) {
            const Surface s = surfaceIn(x, p, k);
            const float2 px = float2(p) + s.place;
            if (some && s.lit && s.back == of.back && dot(s.flat, of.flat) > .99 && dot(s.normal, of.normal) > .95) {
                const float aside = ways.x * px.x + ways.y * px.y;
                if (abs((c.perspective != 0.0 ? s.depth * (ways.z + aside) : s.depth * ways.z + aside) - lies) < near && lightsOf(g.frame, s.triangle) == lightsOf(g.frame, of.triangle)) {
                    keepLight(p, s.index, packLight(its.light)), keepWord(p, s.index, packWidth(its.width) | kTaken);
                    continue;
                }
            }
            const FirstRays r = firstRays(pixel, s, low, high);
            through = through || r.through;
            keepLight(p, s.index, packLight(r.light)), keepWidth(p, s.index, r.width);
            if (n == 0u && k == 0u && s.lit) {
                some = true, of = s, its = r, ways = float3(dot(c.across, s.flat), dot(c.down, s.flat), dot(c.ahead, s.flat));
                const float aside = ways.x * px.x + ways.y * px.y;
                lies = c.perspective != 0.0 ? s.depth * (ways.z + aside) : s.depth * ways.z + aside;
                near = c.pixel * (c.perspective != 0.0 ? s.depth : 1.0);
            }
        }
    }
    if (through) InterlockedOr(groupThroughs, 1u << (id.x >> 2 & 1u | (id.y >> 2 & 1u) << 1));
    groupLow[at] = low, groupHigh[at] = high;
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
    if (at >= 16u) return;
    const uint2 block = uint2(at & 3u, at >> 2), b = group.xy * 4u + block;
    if (any(b >= blocks())) return;
    low = 1.0, high = 0.0;
    for (uint q = 0; q < 4; ++q) {
        const uint i = block.x * 2u + (q & 1u) + (block.y * 2u + (q >> 1)) * 8u;
        low = min(low, groupLow[i]), high = max(high, groupHigh[i]);
    }
    const uint mark = (groupThroughs >> (block.x >> 1 | (block.y >> 1) << 1) & 1u) != 0u ? kSeenThrough : 0u;
    write(seen, int2(b), packSeen(low.x, high.x) | packSeen(low.y, high.y) << 10 | packSeen(low.z, high.z) << 20 | mark);
}
// By csNeed's own rule, of fewer rays and so from a little further about; and where one near by met what is translucent.
// The trial's counters, for study 10: of the tiles that show anything, how many are of one triangle alone, of one plane alone, and
// of the latter how many have every lamp arrive alike; and how many show nothing.
void countTile(uint2 tile) {
    const SurfaceCamera c = g.frame->camera;
    bool whole = true, one = true, plane = true, none = true;
    Surface of = {};
    float3 ways = 0.0;
    float lies = 0.0, near = 0.0;
    for (uint n = 0; n < 64u; ++n) {
        const uint2 id = tile * 8u + uint2(n & 7u, n >> 3);
        if (any(id >= size())) continue;
        const Pixel x = pixelAt(int2(id));
        if (x.count != 0u) none = false;
        if (x.count != 1u) { whole = false; continue; }
        const Surface s = surfaceIn(x, int2(id), 0u);
        if (s.samples != 15u) whole = false;
        const float2 px = float2(id) + s.place;
        if (n == 0u) {
            of = s, ways = float3(dot(c.across, s.flat), dot(c.down, s.flat), dot(c.ahead, s.flat));
            near = .25 * c.pixel * (c.perspective != 0.0 ? s.depth : 1.0);
        }
        const float aside = ways.x * px.x + ways.y * px.y, at = c.perspective != 0.0 ? s.depth * (ways.z + aside) : s.depth * ways.z + aside;
        if (n == 0u) lies = at;
        one = one && s.triangle == of.triangle, plane = plane && s.back == of.back && dot(s.flat, of.flat) > .9999 && dot(s.normal, of.normal) > .9999 && abs(at - lies) < near;
    }
    if (none) { InterlockedAdd(g.own[15], 1u); return; }
    InterlockedAdd(g.own[20], 1u);
    if (!whole) return;
    if (one) InterlockedAdd(g.own[21], 1u);
    if (plane) InterlockedAdd(g.own[22], 1u);
    // One thing with a turning normal: depth and both normals between those of the tile's corners, twice as strictly and less.
    Surface corner[4];
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        const int2 p = int2(tile * 8u + 7u * uint2(k & 1u, k >> 1));
        corner[k] = all(p < int2(size())) ? surfaceIn(pixelAt(p), p, 0u) : of;
    }
    bool round = true, loose = true;
    for (uint n = 0; n < 64u; ++n) {
        const uint2 id = tile * 8u + uint2(n & 7u, n >> 3);
        if (any(id >= size())) continue;
        const Surface s = surfaceIn(pixelAt(int2(id)), int2(id), 0u);
        const float2 t = float2(n & 7u, n >> 3) / 7.0;
        const float4 w = float4((1.0 - t.x) * (1.0 - t.y), t.x * (1.0 - t.y), (1.0 - t.x) * t.y, t.x * t.y);
        float3 flat = 0.0, normal = 0.0;
        float deep = 0.0;
        [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
            flat += w[k] * corner[k].flat, normal += w[k] * corner[k].normal;
            deep += w[k] * (c.perspective != 0.0 ? 1.0 / corner[k].depth : corner[k].depth);
        }
        const float off = abs((c.perspective != 0.0 ? 1.0 / deep : deep) - s.depth) * abs(dot(s.flat, normalize(c.ahead))), px = c.pixel * (c.perspective != 0.0 ? s.depth : 1.0);
        const float turns = dot(normalize(normal), s.normal), leans = dot(normalize(flat), s.flat);
        const bool same = s.back == of.back && lightsOf(g.frame, s.triangle) == lightsOf(g.frame, of.triangle);
        round = round && same && off < .5 * px && turns > .9998 && leans > .998;
        loose = loose && same && off < px && turns > .9992 && leans > .99;
    }
    if (round) InterlockedAdd(g.own[24], 1u);
    if (loose) InterlockedAdd(g.own[25], 1u);
    if (!plane && !loose) return;
    uint3 low = kNone, high = 0u;
    for (int k = 0; k < 16; ++k) {
        const uint w = read(seen, clamp(int2(tile) * 2 + int2(k & 3, k >> 2) - 1, 0, int2(blocks()) - 1));
        const uint3 v = uint3(w & 1023u, w >> 10 & 1023u, w >> 20 & 1023u);
        low = min(low, v), high = max(high, select(v == kNone, uint3(0u), v));
    }
    if (!any(low != kNone && (high == kDiffer || high > low + 2u))) {
        if (plane) InterlockedAdd(g.own[23], 1u);
        if (round) InterlockedAdd(g.own[26], 1u);
        if (loose) InterlockedAdd(g.own[27], 1u);
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csLacking(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= tilesOf())) return;
    countTile(id.xy);
    const int2 b = int2(id.xy) * 2, last = int2(blocks()) - 1;
    const int about = 1 + int(g.frame->sheer >> 8 & 7u);
    uint3 low = kNone, high = 0u;
    uint marks = 0u;
    for (int y = -about; y <= 1 + about; ++y)
        for (int x = -about; x <= 1 + about; ++x) {
            const uint w = read(seen, clamp(b + int2(x, y), 0, last));
            const uint3 v = uint3(w & 1023u, w >> 10 & 1023u, w >> 20 & 1023u);
            if (all(int2(x, y) >= -1) && all(int2(x, y) <= 2)) marks |= w;
            low = min(low, v), high = max(high, select(v == kNone, uint3(0u), v));
        }
    const bool3 needs = low != kNone && (high == kDiffer || high > low + 2u);
    if ((marks & kSeenThrough) != 0u) list(kThrough, id.xy);
    if (any(needs) || (marks & kSeenThrough) != 0u) list(kLacks, id.xy);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csLacked(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    if (group.x == 0u && at == 0u) g.own[kOwnSaid + 6u] = g.tiles[4u * kLacks];
    const uint2 tile = tileAt(kLacks, group.x), id = tile * 8u + lane.xy;
    if (at == 0u) groupThrough = 0u;
    GroupMemoryBarrierWithGroupSync();
    float3 low = 1.0, high = 0.0;
    if (at < 4u && all(tile * 2u + uint2(at & 1u, at >> 1) < blocks()) && (readBack(seen, int2(tile * 2u + uint2(at & 1u, at >> 1))) & kSeenThrough) != 0u) InterlockedOr(groupThrough, 1u);
    if (all(id < size())) {
        const int2 p = int2(id);
        const Pixel x = pixelAt(p);
        for (uint k = 0; k < x.count; ++k) {
            const Surface s = surfaceIn(x, p, k);
            if (!s.lit) continue;
            const uint word = k == 0u ? readBack(width, p) : roomFor(s.index) ? g.spare[2u * s.index + 1u] : 0u;
            if ((word & kTaken) != 0u) {
                const FirstRays r = firstRays(id, s, low, high);
                if (r.through) InterlockedOr(groupThrough, 1u);
                keepLight(p, s.index, packLight(r.light)), keepWidth(p, s.index, r.width);
                continue;
            }
            const float3 v = lightOf(ownLight(p, s.index));
            const Spot spot = spotOf(g.frame, id, s);
            const uint mine = lightsOf(g.frame, s.triangle);
            for (uint j = 0; j < g.frame->lamps; ++j)
                if ((mine >> j & 1u) != 0u && everFaces(g.frame, j, spot)) low[j] = min(low[j], v[j]), high[j] = max(high[j], v[j]);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    setSeen(tile, at, low, high, groupThrough != 0u ? kSeenThrough : 0u);
}
#else
[shader("compute")]
[numthreads(8, 8, 1)]
void csThrough(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    if (!inList(group.x, kThrough, g.edge)) return;
    const uint2 tile = tileAt(kThrough, group.x), id = tile * 8u + lane.xy;
    float3 low = 1.0, high = 0.0;
    ShadowFrame* f = g.frame;
    if (all(id < size())) {
        const int2 p = int2(id);
        const Pixel x = pixelAt(p);
        const uint share = shareOf(id), k0 = pointOf(share, firstOf(share, f->rays));
        for (uint k = 0; k < x.count; ++k) {
            const Surface s = surfaceIn(x, p, k);
            if (!s.lit) continue;
            const Spot spot = spotOf(f, id, s);
            const uint mine = lightsOf(f, s.triangle);
            float3 light = lightOf(ownLight(p, s.index)), width = widthOf(k == 0u ? readBack(width, p) : roomFor(s.index) ? g.spare[2u * s.index + 1u] : 0u);
            for (uint j = 0; j < f->lamps; ++j) {
                if (!everFaces(f, j, spot)) continue;
                Asked o = {};
                ask<Asks::Glass>(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, k0), o, light[j] > 0.0);
                if (o.sent <= 0.0) continue;
                if (o.width > 0.0) light[j] = o.arrived / o.sent, width[j] = o.width;
                if ((mine >> j & 1u) != 0u) low[j] = min(low[j], light[j]), high[j] = max(high[j], light[j]);
            }
            keepLight(p, s.index, packLight(light));
            keepWidth(p, s.index, width);
        }
    }
    setSeen(tile, at, low, high, kSeenThrough);
}
// Where all of it is clear (behind() of cpp/render/shadows/src/node.cpp): the same, by a kernel that knows no
// images; and what the glass lets by is kept apart too, so that kernels without GLASS can ask all other rays (csRestBehind).
[shader("compute")]
[numthreads(8, 8, 1)]
void csClear(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    if (!inList(group.x, kThrough, g.edge)) return;
    const uint2 tile = tileAt(kThrough, group.x), id = tile * 8u + lane.xy;
    float3 low = 1.0, high = 0.0;
    ShadowFrame* f = g.frame;
    if (all(id < size())) {
        const int2 p = int2(id);
        const Pixel x = pixelAt(p);
        const uint share = shareOf(id), k0 = pointOf(share, firstOf(share, f->rays));
        for (uint k = 0; k < x.count; ++k) {
            const Surface s = surfaceIn(x, p, k);
            if (!s.lit) continue;
            const Spot spot = spotOf(f, id, s);
            const uint mine = lightsOf(f, s.triangle);
            float3 light = lightOf(ownLight(p, s.index)), width = widthOf(k == 0u ? readBack(width, p) : roomFor(s.index) ? g.spare[2u * s.index + 1u] : 0u), by = 1.0;
            for (uint j = 0; j < f->lamps; ++j) {
                if (!everFaces(f, j, spot)) continue;
                const CastLamp l = lampAt(f, j, pointFor(f, j, spot, k0));
                float far = 0.0, hit = 0.0, sent = 0.0, past = 0.0;
#ifdef MOVES
                // Of two rays each is of one half of the shutter; one is enough where all stands still.
                const uint rays = (f->sheer & 2u) != 0u || f->turning != 0u || spot.mover != 0u || spot.only < kMoments ? f->rays : 1u;
#else
                const uint rays = 1u;
#endif
                for (uint t = 0; t < rays; ++t) {
                    const CastPoint a = pointFor(f, j, spot, pointOf(share, t ^ firstOf(share, f->rays)));
                    const Spot then = spotThen(f, spot, momentOf(a));
                    const float3 from = then.start(a.pixel);
                    const CastLamp at = lampAt(f, j, a);
                    const float side = sideTo(at, then);
                    float weight;
                    const float3 way = towards(at, from, a.lamp, then.normal * side, far, weight);
                    if (weight <= 0.0) continue;
#ifdef MOVES
                    const uint mask = 1u << momentOf(a);
#else
                    const uint mask = f->mask;
#endif
                    past += weight * letByClear(g.glass, f, at.inside, from + then.lift * side, above(way, then.flat * side), max(far - then.off, 0.0), mask, hit);
                    sent += weight;
                }
                if (sent <= 0.0) continue;
                by[j] = past / sent;
                if (light[j] > 0.0 && hit > 0.0) width[j] = edgeOf(l, hit, far);
                light[j] *= by[j];
                if ((mine >> j & 1u) != 0u) low[j] = min(low[j], light[j]), high[j] = max(high[j], light[j]);
            }
            keepLight(p, s.index, packLight(light)), keepWidth(p, s.index, width);
            if (s.index == kFirstSurface || roomFor(s.index)) g.spare[letsAt(p, s.index)] = packLight(by);
        }
    }
    setSeen(tile, at, low, high, kSeenThrough);
}
#endif

// 256 first rays about a tile say which lamps it needs more of.
[shader("compute")]
[numthreads(8, 8, 1)]
void csNeed(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= tilesOf())) return;
    const int2 b = int2(id.xy) * 2, last = int2(blocks()) - 1;
    for (uint q = 0; q < 4; ++q)  // what csRest finds none in
        if (all(b + int2(q & 1u, q >> 1) <= last)) setEdge(b + int2(q & 1u, q >> 1), 0.0);
    uint3 low = kNone, high = 0u;
    uint marks = 0u, here = 0u;
    for (int y = -1; y <= 2; ++y)
        for (int x = -1; x <= 2; ++x) {
            const uint w = read(seen, clamp(b + int2(x, y), 0, last));
            const uint3 v = uint3(w & 1023u, w >> 10 & 1023u, w >> 20 & 1023u);
            marks |= w;
            if (x == 0 && y == 0) here = w;
            low = min(low, v), high = max(high, select(v == kNone, uint3(0u), v));
        }
    // Two shares a thousandth apart are one that was rounded two ways.
    const bool3 needs = low != kNone && (high == kDiffer || high > low + 2u);
    if (any(needs)) list((marks & kSeenThrough) != 0u ? kNeedThrough : kNeed, id.xy, (needs.x ? 1u : 0u) | (needs.y ? 2u : 0u) | (needs.z ? 4u : 0u) | ((here & kSeenThrough) != 0u ? 8u : 0u));
}

#ifdef GLASS
static const uint kNeedHere = kNeedThrough;
#else
static const uint kNeedHere = kNeed;
#endif
// A window of few pixels holds few points: 32 of two rays each, where an edge is some ten pixels wide, and what those are
// uneven by shows as dots along it. Such a tile asks all four. In pixels, what weightAt lets into the window of one lamp's edge.
// So does one with a surface that answers light by colours of its own: under the step between two of them what two rays leave
// uneven flickers as the shadow slides.
static const float kHoldsEnough = 40.0;
groupshared uint groupMeets, groupFew, groupAnswers;
float windowOf(float width, float2 side, float2 part) {
    const float2 v = clamp(width * part * .5 / max(side, 1e-9), 1.0, 8.0);
    return v.x * v.y;
}

// `behind`: of tiles that have glass about them, by a kernel that asks what is opaque and takes the glass's part from csClear.
void restTile<let behind : bool>(uint3 group, uint3 lane, uint at) {
    const uint those = behind ? kNeedThrough : kNeedHere;
    if (!inList(group.x, those, g.seen)) return;
    uint lamps;
    const uint2 tile = tileAt(those, group.x, lamps), id = tile * 8u + lane.xy;
    const bool some = behind && markedAt(those, group.x);
    ShadowFrame* f = g.frame;
    float3 low = 1.0, high = 0.0, widths = 0.0, met = 0.0;
    const bool here = all(id < size());
    const int2 p = int2(id);
    Pixel x = {};
    if (here) x = pixelAt(p);
    uint rays = f->rays;
    if (rays < kEach) {
        if (at == 0u) groupMeets = 0u, groupFew = 0u, groupAnswers = 0u;
        GroupMemoryBarrierWithGroupSync();
        if (x.count > 0u) {  // by the first surface's first rays
            for (uint k = 0; f->answers != 0u && k < x.count; ++k)
                if (answersLight(f, surfaceIn(x, p, k))) InterlockedOr(groupAnswers, 1u);
            const Surface s = surfaceIn(x, p, 0u);
            const float3 width = widthOf(readBack(width, p));
            if (s.lit && any(width > 0.0)) {
                const Spot spot = spotOf(f, id, s);
                const float2 side = float2(length(spot.across), length(spot.down));
                const float3 row = partOf(spot.at, spot.across / side.x), column = partOf(spot.at, spot.down / side.y);
                uint few = 0u, meets = 0u;
                for (uint j = 0; j < f->lamps; ++j)
                    if ((lamps >> j & 1u) != 0u && width[j] > 0.0) ++meets, few += windowOf(width[j], side, float2(row[j], column[j])) < kHoldsEnough ? 1u : 0u;
                InterlockedAdd(groupMeets, meets), InterlockedAdd(groupFew, few);
            }
        }
        GroupMemoryBarrierWithGroupSync();
        if (2u * groupFew > groupMeets || groupAnswers != 0u) rays = kEach;
    }
    if (here) {
        const uint share = shareOf(id), first = firstOf(share, f->rays);
        for (uint k = 0; k < x.count; ++k) {
            const Surface s = surfaceIn(x, p, k);
            if (!s.lit) continue;
            const Spot spot = spotOf(f, id, s);
            const uint asks = lamps & lightsOf(f, s.triangle);
            const float3 light0 = lightOf(ownLight(p, s.index));
            const float3 width0 = widthOf(k == 0u ? readBack(width, p) : roomFor(s.index) ? g.spare[2u * s.index + 1u] : 0u);
            float3 light = 1.0, width = 0.0, weight = kUnknown;
            const float3 lets = letsPast(p, s.index, some);
            for (uint j = 0; j < f->lamps; ++j) {
                if (!everFaces(f, j, spot)) continue;
                if ((asks >> j & 1u) == 0u) {
                    light[j] = light0[j];
                    continue;
                }
                Asked o = {};
                {   // the first ray, as csFirst found it
                    const CastPoint a = pointFor(f, j, spot, pointOf(share, first));
                    const Spot then = spotThen(f, spot, momentOf(a));
                    float far, weight;
                    const CastLamp l = lampAt(f, j, a);
                    towards(l, then.start(a.pixel), a.lamp, then.normal * sideTo(l, then), far, weight);
                    if (weight > 0.0) o.arrived = weight * (behind ? (light0[j] > 0.0 ? 1.0 : 0.0) : light0[j]), o.sent = weight, o.width = width0[j], o.met = width0[j] > 0.0 ? 1.0 : 0.0;
                }
#ifdef GLASS
#ifdef MOVES
                const bool one = rays > 2u;  // of two rays each is of one half of the shutter
#else
                const bool one = true;
#endif
                if (f->apart != 0u && one) {
                    // What the glass lets by changes little over a lamp: the first ray's stands for all, and neighbours
                    // share theirs as they share the rest.
                    Asked by = {};
                    if (light0[j] > 0.0) by.arrived = light0[j], by.sent = 1.0;
                    else ask<Asks::Glass>(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, pointOf(share, first)), by);
                    o.arrived = light0[j] > 0.0 ? o.sent : 0.0;
                    for (uint t = 1; t < rays; ++t) ask<Asks::Opaque>(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, pointOf(share, (t ^ first))), o);
                    if (by.sent > 0.0) o.arrived *= by.arrived / by.sent;
                } else
#endif
                for (uint t = 1; t < rays; ++t) ask(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, pointOf(share, (t ^ first))), o);
                if (o.sent > 0.0) light[j] = o.arrived / o.sent * lets[j], weight[j] = o.sent / float(rays);
                if (o.met > 0.0) width[j] = o.width / o.met;
            }
            keepLight(p, s.index, packLight(light));
            keepWord(p, s.index, packWidth(weight) | kWeighs);
            low = min(low, light), high = max(high, light);
            widths += width, met += select(width > 0.0, float3(1.0), float3(0.0));
        }
    }
    groupLow[at] = low, groupHigh[at] = high, groupWidth[at] = widths, groupMet[at] = met;
    GroupMemoryBarrierWithGroupSync();
    if (at >= 4u) return;
    const uint2 quarter = uint2(at & 1u, at >> 1);
    lowHigh(quarter, low, high);
    widths = 0.0, met = 0.0;
    for (uint q = 0; q < 16; ++q) widths += groupWidth[inQuarter(quarter, q)], met += groupMet[inQuarter(quarter, q)];
    const uint2 b = tile * 2u + quarter;
    if (all(b < blocks())) setEdge(int2(b), select(high - low > 2e-3, max(widths / max(met, 1.0), 1e-6), float3(0.0)));
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csRest(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { restTile<false>(group, lane, at); }
#ifndef GLASS
[shader("compute")]
[numthreads(8, 8, 1)]
void csRestBehind(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { restTile<true>(group, lane, at); }
#endif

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

// The edges' width at a pixel: between the four blocks about it, of those that have an edge.
float3 widthNear(int2 p) {
    const int2 t = (p - 2) >> 2, last = int2(blocks()) - 1;
    float3 sum = 0.0, all = 0.0;
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x) {
            const int2 q = clamp(t + int2(x, y), 0, last);
            const float2 d = 1.0 - abs((float2(p) + .5) / 4.0 - (float2(q) + .5));
            const float3 v = edgeAt(q), w = max(d.x * d.y, 1e-3) * select(v > 0.0, float3(1.0), float3(0.0));
            sum += v * w, all += w;
        }
    return sum / max(all, 1e-6);
}

// A step on a surface is one over the lamp, as seen by what stands between. An edge is as wide along a way as the lamp is
// long along that: across a strip of light it is narrow, whatever the strip's length.
float3 partOf(float3 at, float3 way) {
    float3 o = 1.0;
    for (uint j = 0; j < g.frame->lamps; ++j) {
        const CastLamp l = g.frame->lamp[j];
        if (l.kind == kCastSun || l.kind == kCastBall) continue;
        const float3 to = l.at - at;
        const float leaves = dot(to, l.away);
        const float3 d = way - to * (dot(way, l.away) / (abs(leaves) > 1e-3 * length(to) ? leaves : 1e-3 * length(to)));
        o[j] = min(l.halfU / max(abs(dot(d, l.u)), 1e-6), l.halfV / max(abs(dot(d, l.v)), 1e-6)) / max(l.halfU, l.halfV);
    }
    return min(o, 1.0);
}

// A surface's plane, and a pixel's two sides on it: all that a neighbour must agree with.
struct Plane {
    float3 flat;
    float ahead, x, y;  // the plane's normal by the camera's ways: a depth and a pixel give a distance from the plane
    float at, tolerance;
};
float along(Plane m, float2 px, float depth) {
    const float aside = m.x * px.x + m.y * px.y;
    return g.frame->camera.perspective != 0.0 ? depth * (m.ahead + aside) : depth * m.ahead + aside;
}
// `part`: along the pixel's rows and its columns, what of a lamp's widest edge one is that lies across that way.
Plane planeOf(uint2 p, uint2 key, out float2 side, out float3 part[2]) {
    const SurfaceCamera c = g.frame->camera;
    const float2 px = float2(p) + .5;
    Plane m;
    m.flat = fromOctahedral(key.y, 14);
    m.ahead = dot(c.ahead, m.flat), m.x = dot(c.across, m.flat), m.y = dot(c.down, m.flat);
    m.at = along(m, px, asfloat(key.x));
    float3 across, down;
    sides(c, sight(c, px), asfloat(key.x), m.flat, across, down);
    side = float2(length(across), length(down));
    const float3 way = sight(c, px);
    const float3 at = c.origin + way * asfloat(key.x) + (c.perspective == 0.0 ? c.across * px.x + c.down * px.y : float3(0.0));
    part[0] = partOf(at, across / side.x), part[1] = partOf(at, down / side.y);
    m.tolerance = 1.0 / (side.x * 1.5 + 1e-4);
    return m;
}
// Which of a neighbour's surfaces is this one, and how well: its point within a pixel and a half of the plane, its normal
// within some 25 degrees. None: false.
bool matching(Plane m, int2 p, out uint index, out float weight) {
    const uint2 first = g.k.Load(int3(p, 0));
    const uint n = first.y >> 28;
    index = kFirstSurface;
    weight = 0.0;
    if (n == 0u) return false;
    weight = saturate(1.0 - abs(along(m, float2(p) + .5, asfloat(first.x)) - m.at) * m.tolerance);
    if (weight > 0.0 && dot(fromOctahedral(first.y, 14), m.flat) > .9) return true;
    if (n == 1u) return false;
    const uint more = g.more.Load(int3(p, 0));
    for (uint j = 0; j + 1u < n; ++j) {
        const uint2 key = g.others[more + j].xy;
        weight = saturate(1.0 - abs(along(m, float2(p) + .5, asfloat(key.x)) - m.at) * m.tolerance);
        index = more + j;
        if (weight > 0.0 && dot(fromOctahedral(key.y, 14), m.flat) > .9) return true;
    }
    return false;
}

// The filter along a line: 1 2 2 2 1; 1 2 1 or less where the edge is narrow, 1 2 2 2 2 2 2 2 1 where it is wide. It reaches
// over a quarter of an edge; twice as far was measurably soft.
struct Reach { float3 three, five, nine; };
Reach reachOf(float3 width, float side) {
    const float3 x = width / side * .5;
    Reach r = { saturate(x - .5), saturate(x * .5 - 1.0), saturate(x * .125 - 1.0) };
    return r;
}
float3 weightAt(Reach r, int a) {
    return a == 1 ? r.three * (1.0 + r.five) : a == 2 ? r.five * (1.0 + r.nine) : a == 3 ? 2.0 * r.nine : r.nine;
}

// A surface asks for itself where the filter's window is less open than the first: its rays are the same points for each
// such surface, and the eight about it have other ones, so that where their window is half open they tell more than
// sixteen of its own, and light that falls through a slit is even along its beam. (At a quarter an edge seen flat flickers as
// the camera goes.) And where fewer of those that the window has room for are on its surface than the second.
static const float kOpen = .5, kFull = .6;
static const uint kFirstOwn = 4u;  // of a surface's own
static const uint kCalm = 16u;     // rays that all agree are enough to ask no more

[shader("compute")]
[numthreads(8, 8, 1)]
void csAlone(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    if (!inList(group.x, kEdge, g.between)) return;
    const uint2 id = tileAt(kEdge, group.x) * 8u + lane.xy;
    if (group.x == 0u && all(lane.xy == 0u)) [ForceUnroll] for (uint t = 0; t < 5; ++t) g.own[kOwnSaid + t] = g.tiles[4u * t];
    if (any(id >= size())) return;
    const int2 p = int2(id);
    const float3 width = widthNear(p);
    if (!any(width > 0.0)) return;
    uint marks = 0u;
    for (int b = 0; b < 9; ++b) marks |= read(seen, clamp((p >> 2) + int2(b % 3, b / 3) - 1, 0, int2(blocks()) - 1));
    const bool some = (read(seen, p >> 2) & kSeenThrough) != 0u;
    const Pixel x = pixelAt(p);
    for (uint k = 0; k < x.count; ++k) {
        float2 side;
        float3 along[2];
        const Plane m = planeOf(id, keyIn(x, k), side, along);
        float3 low = lightOf(keptLight(p, indexIn(x, k))), high = low, cover = 1.0, room = 1.0, part[2];
        uint many = 1u;
        [ForceUnroll] for (uint axis = 0; axis < 2; ++axis) {
            const int2 way = axis == 0u ? int2(1, 0) : int2(0, 1);
            Reach r = reachOf(width * along[axis], side[axis]);
            r.nine = 0.0;
            float3 all = 2.0;
            room *= (2.0 + 2.0 * (weightAt(r, 1) + weightAt(r, 2))) / 8.0;
            for (int t = -2; t <= 2; ++t) {
                const int2 q = p + way * t;
                if (t == 0 || any(q < 0) || any(q >= int2(size()))) continue;
                uint index;
                float w;
                if (!matching(m, q, index, w)) continue;
                const float3 v = lightOf(keptLight(q, index));
                low = min(low, v), high = max(high, v);
                ++many;
                all += w * weightAt(r, abs(t));
            }
            part[axis] = all / 8.0;
            cover *= part[axis];
        }
        bool3 asks = (room < kOpen || cover < kFull * room) && width > 0.0;
        if (g.frame->reach != 0u) {
            const uint mine = lightsOf(g.frame, surfaceIn(x, p, k).triangle);
            asks = asks && bool3((mine & 1u) != 0u, (mine & 2u) != 0u, (mine & 4u) != 0u);
        }
        if (many * g.frame->rays >= kCalm) asks = asks && high - low > 2e-3;
        if (!any(asks)) continue;
        // A floor seen flat has its neighbours along its rows, a leg along its columns: it goes on sharing that way.
        const bool row = all(part[0] >= .9 || !asks), column = all(part[1] >= .9 || !asks);
        InterlockedAdd(g.own[kOwnSaid + 5u], (asks.x ? 1u : 0u) + (asks.y ? 1u : 0u) + (asks.z ? 1u : 0u));
        const uint head = (marks & kSeenThrough) != 0u ? kOwnThrough : 0u;
        uint o;
        InterlockedAdd(g.own[head + kOwnCount], 1u, o);
        if (o >= g.frame->list) continue;
        if (opensGroup(o)) InterlockedAdd(g.own[head], 1u);
        const uint at = kOwnHead + 2u * (head != 0u ? g.frame->list - 1u - o : o);
        g.own[at] = id.x | id.y << 16;
        g.own[at + 1u] = k | (asks.x ? 4u : 0u) | (asks.y ? 8u : 0u) | (asks.z ? 16u : 0u) | (row ? 1u : column ? 2u : 3u) << 5 | (some ? 1u << 7 : 0u);
    }
}

// All or none of the light for a quarter of the rays, one to each quarter of the lamp, and for those that the surface asked
// before: the others would say so too. In a second view it has asked none, and behind glass asked `apart` those hold the
// glass's part: half of the rays then. And half of them where it is what a thing lets by that light falls through: at the
// edge of such a shade a quarter agreed too often, and drew it too large.
bool settledBy(uint asked, Asked o, float before, bool apart) {
    if ((asked != kFirstOwn && asked != 2u * kFirstOwn) || o.sent <= 0.0 || o.mixed) return false;
    return asked != kFirstOwn || g.spare != nullptr && (o.first <= 0.0 ? before <= 0.0 : !apart && o.first >= 1.0 && before >= .9999);
}

// A surface's own rays draw the edge that crosses its pixel, so they need all of the pixel that is on it: from between the
// samples' places alone, half of it, the edge comes out as steps. A corner of the pixel lies between the samples of the two
// neighbours beside it, so where all of those are on the surface's plane no other wall begins before it.
void widen(int2 p, Pixel x, uint k, Surface s, inout Within to) {
    float2 side;
    float3 part[2];
    const Plane m = planeOf(uint2(p), keyIn(x, k), side, part);
    uint on = 0u;  // left, right, up, down
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
        const int2 q = p + (i < 2u ? int2(int(2u * i) - 1, 0) : int2(0, int(2u * i) - 5));
        if (any(q < 0) || any(q >= int2(size()))) continue;
        uint index;
        float w;
        if (pixelAt(q).count == 1u && surfaceIn(pixelAt(q), q, 0u).samples == 15u && matching(m, q, index, w)) on |= 1u << i;
    }
    [ForceUnroll] for (uint c = 0; c < 4; ++c)
        if ((s.seen >> c & 1u) != 0u && (on >> (c & 1u) & 1u) != 0u && (on >> (2u + (c >> 1)) & 1u) != 0u)
            to.corner[c] = float2(c & 1u, c >> 1) - s.place;
}

// Those that share on hold four sets of points between them, the others all the same one: others would leave a pattern.
//
// Some surfaces are done after four rays of one lamp and some after sixteen of three. A thread takes the next of the list as it
// ends with one, so that none waits for the slowest of those beside it, and asks one ray a turn. Where the pass is in parts,
// `seen` says how far into the list the threads of one go: each may take one surface past it, and leaves none.
// `behind`: as in restTile.
void ownRays<let behind : bool>() {
    ShadowFrame* f = g.frame;
#ifdef GLASS
    const bool back = g.spare != nullptr;  // a second view's are all in front
#else
    const bool back = behind;
#endif
    const uint many = min(g.own[(back ? kOwnThrough : 0u) + kOwnCount], f->list), until = g.seen.y != 0u ? g.seen.x : ~0u;
    uint next = 0u;
    int2 p = 0;
    uint index = 0u, what = 0u, set = 0u, asks = 0u;
    uint left = 0u, j = 0u, asked = 0u;  // its lamps still to ask, the one asked now, and that one's rays so far
    Spot spot = {};
    float3 light = 0.0, lets = 1.0;
    Asked o = {}, by = {};
    for (;;) {
        if (left == 0u) {
            if (next >= until) break;
            InterlockedAdd(g.tiles[kTurn + (back ? 1u : 0u)], 1u, next);
            if (next >= many) break;
            const uint where = kOwnHead + 2u * (back ? f->list - 1u - next : next), at = g.own[where];
            what = g.own[where + 1u];
            const uint2 px = uint2(at & 0xffffu, at >> 16);
            p = int2(px);
            const Pixel x = pixelAt(p);
            const Surface s = surfaceIn(x, p, what & 3u);
            if (!s.lit) continue;
            index = s.index, spot = spotOf(f, px, s), light = lightOf(ownLight(p, s.index));
            if (behind) lets = letsPast(p, s.index, (what >> 7 & 1u) != 0u);
            widen(p, x, what & 3u, s, spot.within);
            const uint goes = what >> 5 & 3u;
            asks = f->own, set = goes == 1u ? px.x & 3u : goes == 2u ? px.y & 3u : 0u;
            for (uint k = 0; k < f->lamps; ++k) if ((what >> (2u + k) & 1u) != 0u && everFaces(f, k, spot)) left |= 1u << k;
            j = firstbitlow(left), asked = 0u, o = {}, by = {};
        }
        if (left != 0u) {
            const CastPoint a = pointAt(f, pointsFor(f->lamp[j]), (16u * set + (asked < asks ? asked : asked - asks)) & (kPoints - 1u), spot);
            uint all = asks;
#ifdef GLASS
            if (f->apart != 0u) {  // the glass's part by a few rays, after the others
                if (asked < asks) ask<Asks::Opaque, false>(g.scene, g.glass, f, j, spot, a, o);
                else ask<Asks::Glass>(g.scene, g.glass, f, j, spot, a, by);
                all += f->apart;
            } else
#endif
            ask<Asks::Both, false>(g.scene, g.glass, f, j, spot, a, o);
            ++asked;
            // Behind glass a surface that had no light isn't settled by four rays, which would leave dark pixels where it sees its lamp
            // past an edge; and what the share of the light was rounded by is allowed for.
            if (asked < asks && settledBy(asked, o, behind ? light[j] / lets[j] + 2e-3 : light[j], all != asks)) asked = asks;
            if (asked == asks && o.arrived == 0.0) asked = all;  // nothing for the glass to take from
            if (asked < all) continue;
            if (by.sent > 0.0) o.arrived *= by.arrived / by.sent;
            light[j] = o.sent > 0.0 ? o.arrived / o.sent * lets[j] : 1.0;
            left &= left - 1u, j = firstbitlow(left), asked = 0u, o = {}, by = {};
            if (left != 0u) continue;
        }
        if (g.spare == nullptr) {  // a second view's (from_first.slang)
            keepLight(p, index, packLight(light));
            continue;
        }
        keepLight(p, index, packLight(light, what >> 5 & 3u));
        const float3 w = weighs(index == kFirstSurface ? readBack(width, p) : roomFor(index) ? g.spare[2u * index + 1u] : 0u, kUnknown);
        keepWord(p, index, packWidth(select(bool3((what & 4u) != 0u, (what & 8u) != 0u, (what & 16u) != 0u), float3(0.0), w)) | kWeighs);
    }
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwn() { ownRays<false>(); }
#ifndef GLASS
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnBehind() { ownRays<true>(); }
#endif
// The lamps that a surface goes on to share along this way: where one lamp's edge is narrow and another's is wide, it asks
// the first for itself, and the other's few rays are nothing without the neighbours'.
bool3 shares<let down : bool>(int2 p, uint index, uint goes) {
    if (goes == 0u || goes == (down ? 2u : 1u)) return true;
    return widthOf(index == kFirstSurface ? read(width, p) : roomFor(index) ? g.spare[2u * index + 1u] : 0u) > 0.0;
}

float3 weighsAt(int2 p, uint index, float3 none) { return weighs(index == kFirstSurface ? read(width, p) : roomFor(index) ? g.spare[2u * index + 1u] : 0u, none); }

void gather<let down : bool>(uint group, uint2 lane) {
    if (!inList(group, down ? kEdge : kNear, g.seen)) return;
    const uint2 id = tileAt(down ? kEdge : kNear, group) * 8u + lane;
    if (any(id >= size())) return;
    const int2 p = int2(id), way = down ? int2(0, 1) : int2(1, 0);
    const float3 width = widthNear(p);
    const bool edge = any(width > 0.0);
    const Pixel x = pixelAt(p);
    for (uint k = 0; k < max(x.count, 1u); ++k) {
        const uint index = indexIn(x, k);
        const uint kept = down ? keptBetween(p, index) : keptLight(p, index), goes = kept >> 30;
        uint result = kept;
        const bool3 shared = edge && x.count > 0u ? shares<down>(p, index, goes) : bool3(false);
        if (any(shared)) {
            float2 side;
            float3 along[2];
            const Plane m = planeOf(id, keyIn(x, k), side, along);
            const Reach r = reachOf(width * along[down ? 1 : 0], down ? side.y : side.x);
            const int far = any(r.nine > 0.0) ? 4 : any(r.five > 0.0) ? 2 : 1;
            // The second pass has means of many rays, whose own weights differ too little to matter.
            // A neighbour without a weight is taken as this surface; and where this one has none, all count alike: a weight is
            // an amount of light, which goes with the lamp's distance, and says nothing beside a number that is none.
            const float3 known = down ? float3(0.0) : weighsAt(p, index, 0.0), mine = select(known > 0.0, known, float3(1.0));
            float3 all = 2.0 * mine, sum = lightOf(kept) * all;
            for (int t = -far; t <= far; ++t) {
                const int2 q = p + way * t;
                if (t == 0 || any(q < 0) || any(q >= int2(size()))) continue;
                uint near;
                float w;
                if (!matching(m, q, near, w)) continue;
                const float3 f = w * weightAt(r, abs(t)) * (down ? float3(1.0) : select(known > 0.0, weighsAt(q, near, mine), float3(1.0)));
                sum += lightOf(down ? keptBetween(q, near) : keptLight(q, near)) * f;
                all += f;
            }
            result = packLight(select(shared, sum / all, lightOf(kept)), goes);
        }
        if (down) keepLight(p, index, result);
        else keepBetween(p, index, result);
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAcross(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { gather<false>(group.x, lane.xy); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csDown(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { gather<true>(group.x, lane.xy); }
