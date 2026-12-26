// How much of up to three lamps arrives at each surface of each pixel, by rays that neighbours share (shadows.h says what
// goes in and comes out; perf/tools/shadows has the study, its numbers and what was tried and left out).
//
// A lamp is asked at 64 points. A pixel asks a few of them, its neighbours in a block of 4 x 4 the others, and a small
// filter along the surface puts them together; where an edge is wide it reaches over four blocks, whose 256 points are all
// different. The pattern repeats every 8 pixels and is the same in every frame, so nothing here reads another frame and
// nothing boils.
//
//   csFirst   one ray a surface and lamp, over the whole picture; and the others at once, in the tiles of 8 x 8 where some
//             reached a lamp and some missed it. By 4 x 4, what was found and how wide the edges are (Block)
//   csThrough what is translucent takes of those rays, in the tiles where one of them met any; csClear, where all of it is clear
//   csNeed    the tiles that agree in themselves and not with what is near by; or that glass makes uneven
//   csRest    the other rays there
//   csEdges   the tiles near an edge; and a second list one step taller, for the pass across that feeds the pass down
//   csAcross, csDown   the filter. It knows how many rays lie in each window, and lists the surfaces that have too few: those that
//             too few neighbours lie on, or whose edge is too narrow to share
//   csOwn     their own rays, each lamp by itself; csKeep puts them in the light, once nobody reads it any more
//   csOwnAgain   the same for a second view, whose surfaces from_first.slang lists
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
namespace kept {  // it has an Asked of its own
#include "../kept/product.slang"
}

struct Push<Lights, Rows, Blocks> {
    ShadowFrame* frame;
    uint* tiles;   // five lists of tiles: kTileHead words, their dispatches' arguments first, and then the lists one after
                   // another. Of a second view the words alone
    uint* own;     // of a first view the surfaces that ask for themselves (Alone) and the queue of their lamps, after kOwnHead words;
                   // of a second one from_first.slang's list
    uint* rest;    // of a pixel's other surfaces, by Surface::index: the light
    [MayBeNullIn("csOwnAgain")]
    uint* spare;   // of the same: `width`, and the two words of `between`. And after those what glass lets by (letsAt)
    uint4* others;  // Surfaces::rest
    uint2 part;     // where a part of the pass begins (firstRow, inList)
    // Textures, as a pass has them: to read alone, or to write.
    Lights light;    // the lamps' shares
    Rows between;    // of the filter's first pass, by row: the light, and how many rays it stands for (Row); where rays are asked,
                     // the product of engine.copies (trace.slang)
    Lights width;    // of the edge that the first ray met, by lamp; once a tile has asked more, how much light its rays stand for
    Blocks blocks;   // by 4 x 4: Block
    CastScene glass;  // what casts and is translucent, apart, where anything is
    CastScene scene;  // what is opaque
    DescriptorHandle<Texture2D<uint2>> k;  // and these three with `others`, the view's Surfaces
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
[[vk::push_constant]] ConstantBuffer<Push<uint2, uint2, uint2>> g;

// Where a device holds one dispatch to some milliseconds (a Mac's), a pass is several, each of some rows of tiles or of some
// groups of its list. `part` says where such a part begins; and beside it 1 where the groups are not the list's own number
// (rays/parts.h), so that some have nothing to do.
uint firstRow() { return g.part.x; }  // csFirst's
bool inList(inout uint group, uint which, uint2 part) {
    group += part.x;
    return (part.y & 1u) == 0u || group < g.tiles[4u * which];
}

// The words of a handle are a texture as the pass has it. In Metal no words are one: there the block once more has them as
// what they are, and any may be read as one to write.
[[vk::push_constant]] ConstantBuffer<Push<DescriptorHandle<RWTexture2D<uint>>, DescriptorHandle<RWTexture2D<uint2>>, DescriptorHandle<RWTexture2D<uint4>>>> gMetal;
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
#ifdef MOVES
uint* copies() { return (uint*)(uint64_t(g.between.x) | uint64_t(g.between.y) << 32); }
#endif

// The lists of tiles, their arguments 4 words each. The last two and the one of single places only of a view that goes on (below).
static const uint kNeed = 0u, kEdge = 1u, kNear = 2u, kNeedThrough = 3u, kThrough = 4u, kWhole = 5u, kFew = 6u, kLone = 7u;
uint2 size() { return uint2(g.frame->camera.width, g.frame->camera.height); }
uint2 blocksOf() { return (size() + 3u) / 4u; }
uint2 tilesOf() { return (size() + 7u) / 8u; }
uint tileList(uint which) { return kTileHead + which * tilesOf().x * tilesOf().y; }

// A view that goes on from light that another node has (cpp/render/kept/kept.h): `part` says so, and its record of who is left to be asked
// stands after the lists. The light of all others is in the images before anyone is asked, and is finished; a neighbour takes it as it
// is, and nobody changes it.
bool goesOn() { return (g.part.y & 2u) != 0u; }
static const uint kFewRoom = 32u;  // the most places of a tile that are asked one by one
kept::Asked left() {
    kept::Asked o = { g.tiles + tileList(kLone + kFewRoom), size(), kept::kBitsOfLamps };
    return o;
}
// Which lamps are asked for at a pixel.
uint askedAt(int2 p) { return goesOn() ? left().here(uint2(p)) : 7u; }
bool someAsked(uint2 tile) { return !goesOn() || left().any(tile); }
// The n-th tile of those, or of the view the one at `at`; of a pass whose groups are as many as the view's by 64. None: false.
bool theTile(uint2 group, uint lane, inout uint2 at) {
    if (!goesOn()) return all(at < tilesOf());
    const uint n = 64u * (group.y * ((tilesOf().x + 7u) / 8u) + group.x) + lane;
    if (n >= left().count()) return false;
    at = left().tile(n);
    return true;
}
static const float kFinished = 16.0;  // the rays that a finished share stands for

// Three shares in ten bits each.
uint packLight(float3 v, uint more = 0u) {
    const uint3 u = uint3(saturate(v) * 1023.0 + 0.5);
    return u.x | u.y << 10 | u.z << 20 | more << 30;
}
float3 lightOf(uint w) { return float3(w & 1023u, w >> 10 & 1023u, w >> 20 & 1023u) * (1.0 / 1023.0); }
// Three widths as the upper bits of halves, ten each; more than none stays so.
uint packWidth(float3 w) {
    const uint3 h = uint3(f2h(w.x), f2h(w.y), f2h(w.z)) >> 5;
    const uint3 u = select(w > 0.0, max(h, uint3(1u)), uint3(0u));
    return u.x | u.y << 10 | u.z << 20;
}
float3 widthOf(uint w) { return float3(h2f((w & 1023u) << 5), h2f((w >> 10 & 1023u) << 5), h2f((w >> 20 & 1023u) << 5)); }
// What is known of 4 x 4 pixels.
struct Block {
    uint seen;     // what their first rays found, ten bits a lamp (packSeen), and kSeenThrough
    float3 width;  // the edges' width, metres on the receiver, by lamp; none: 0
    uint more;     // of its tile: for which lamps the finished light about it says otherwise, a bit each; and 8 where something answers light by colours of its own
    float3 guess;  // the width by the first rays alone, of any that something stopped
};
Block blockOf(uint4 w) { return { w.x, widthOf(w.y), w.z, widthOf(w.w) }; }
uint4 packBlock(Block b) { return uint4(b.seen, packWidth(b.width), b.more, packWidth(b.guess)); }
// Of a tile where nobody is asked: nothing.
Block blockAt(int2 b) {
    if (!someAsked(uint2(b) / 2u)) return { packSeen(1.0, 0.0) * 0x100401u, float3(0.0), 0u, float3(0.0) };
    return blockOf(read(blocks, b));
}
bool3 those(uint lamps) { return bool3((lamps & 1u) != 0u, (lamps & 2u) != 0u, (lamps & 4u) != 0u); }
uint bitsOf(bool3 v) { return (v.x ? 1u : 0u) | (v.y ? 2u : 0u) | (v.z ? 4u : 0u); }
// And from the tile's asking more on, in the same place and form, how much light each lamp's rays of a surface stand for: what neighbours'
// shares are put together by. Two rays to the dim side of a near lamp say less of it than two to its bright side, and a plain
// mean of the shares made shadows there lighter than they are. A lamp that the surface has asked for itself has none.
static const uint kWeighs = 1u << 30, kFour = 1u << 31;  // the second: of four rays, not two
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
uint widthWord(int2 p, uint index) { return index == kFirstSurface ? read(width, p) : roomFor(index) ? g.spare[3u * index] : 0u; }
uint widthWordBack(int2 p, uint index) { return index == kFirstSurface ? readBack(width, p) : roomFor(index) ? g.spare[3u * index] : 0u; }
void keepWord(int2 p, uint index, uint word) {
    if (index == kFirstSurface) write(width, p, word);
    else if (roomFor(index)) g.spare[3u * index] = word;
}
void keepWidth(int2 p, uint index, float3 width) { keepWord(p, index, packWidth(width)); }
// A surface's row: its light; the rays that says it, by lamp; of which lamps two shares in it differ; how many of the four
// nearest there are on the surface.
struct Row { float3 light, rays; uint differ, many; };
Row rowOf(uint2 w) { return { lightOf(w.x), float3(w.y & 255u, w.y >> 8 & 255u, w.y >> 16 & 255u) * .25, w.y >> 24 & 7u, w.y >> 27 }; }
uint2 packRow(Row v) {
    const uint3 u = uint3(min(v.rays * 4.0 + .5, 255.0));
    return uint2(packLight(v.light), u.x | u.y << 8 | u.z << 16 | v.differ << 24 | v.many << 27);
}
Row rowAt(int2 p, uint index) {
    if (askedAt(p) == 0u) return { lightOf(ownLight(p, index)), float3(kFinished), 0u, 4u };
    return rowOf(index == kFirstSurface ? read(between, p) : roomFor(index) ? uint2(g.spare[3u * index + 1u], g.spare[3u * index + 2u]) : uint2(~0u, 0u));
}
void keepRow(int2 p, uint index, Row v) {
    const uint2 w = packRow(v);
    if (index == kFirstSurface) write(between, p, w);
    else if (roomFor(index)) g.spare[3u * index + 1u] = w.x, g.spare[3u * index + 2u] = w.y;
}

// What a 4 x 4's first rays found of a lamp: the one share that all of them did, 0 to kSame - 1; that they differ; or that
// none was asked. Behind glass, too, most of a picture finds one share everywhere, and needs no more.
static const uint kAskedAll = 16u;  // in Block::more: its tile needs no more rays
static const uint kSame = 1021u, kDiffer = 1022u, kNone = 1023u;
uint packSeen(float low, float high) { return low > high ? kNone : high - low > 2e-3 ? kDiffer : min(uint(low * float(kSame - 1u) + .5), kSame - 1u); }

// What the glass on its first ray lets by of each lamp's light, for a surface of a tile where some ray met glass: in `spare`, after the others'.
uint letsAt(int2 p, uint index) { return 3u * g.frame->room + g.frame->list + (goesOn() ? 16u * tilesOf().x * tilesOf().y : 0u) + (index == kFirstSurface ? uint(p.y) * size().x + uint(p.x) : size().x * size().y + index); }
float3 letsPast(int2 p, uint index, bool some) { return some && (index == kFirstSurface || roomFor(index)) ? lightOf(g.spare[letsAt(p, index)]) : float3(1.0); }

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

// The kernels that ask rays have a thread for each lamp of each place of a tile: none waits for one lamp's ray to begin the next
// one's, and holds registers through both. What the three find goes into one word, by the first lamp's.
static const uint kThreads = 64u * kNodeLamps;
groupshared uint groupMost, groupRest, groupThrough, groupAnswers, groupLit, groupDark;
groupshared float groupLight[kThreads], groupWidth[kThreads], groupThird[kThreads];  // of the surface that they are at: its share, the edge's width, and what a kernel has besides
groupshared float groupLow[kThreads], groupHigh[kThreads], groupNarrow[kThreads], groupMet[kThreads];  // of all of a pixel's surfaces
static const uint kSeenThrough = 1u << 30;  // in Block::seen, of each block of a tile: some ray of the tile met what is translucent

float3 three(uint lane, groupshared float from[kThreads]) { return float3(from[lane], from[64u + lane], from[128u + lane]); }
void begins(uint at, uint count) {
    if (at == 0u) groupMost = 0u, groupRest = 0u, groupThrough = 0u, groupAnswers = 0u, groupLit = 0u, groupDark = 0u;
    groupLow[at] = 1.0, groupHigh[at] = 0.0, groupNarrow[at] = 0.0, groupMet[at] = 0.0;
    GroupMemoryBarrierWithGroupSync();
    if (at < 64u) InterlockedMax(groupMost, count);
}
void found(uint at, float low, float high) { groupLow[at] = min(groupLow[at], low), groupHigh[at] = max(groupHigh[at], high); }
void metAt(uint at, float width) { if (width > 0.0) groupNarrow[at] += narrowness(width), groupMet[at] += 1.0; }

uint inQuarter(uint2 quarter, uint q) { return quarter.x * 4u + (q & 3u) + (quarter.y * 4u + (q >> 2)) * 8u; }

// A tile, and where it matters the lamps that it is listed for: 12, 12 and 3 bits. Then two that a list has for itself.
static const uint kMarked = 1u << 31, kAll = 1u << 27;  // it has glass about it itself; all four rays
void list(uint which, uint2 tile, uint lamps = 0u, uint marks = 0u) {
    uint o;
    InterlockedAdd(g.tiles[4u * which], 1u, o);
    g.tiles[tileList(which) + o] = tile.x | tile.y << 12 | lamps << 24 | marks;
}
uint2 tileAt(uint which, uint group, out uint lamps, out uint marks) {
    const uint t = g.tiles[tileList(which) + group];
    lamps = t >> 24 & 7u, marks = t & (kMarked | kAll);
    return uint2(t & 0xfffu, t >> 12 & 0xfffu);
}
uint2 tileAt(uint which, uint group) {
    uint lamps, marks;
    return tileAt(which, group, lamps, marks);
}

// A tile's four blocks, by what its threads found: with it the kernels end. `more`: csFirst's, for Block::more.
enum Ends { First, Glass, More };
void endsTile<let of : Ends>(uint2 tile, uint at, uint lamps, uint more = 0u) {
    GroupMemoryBarrierWithGroupSync();
    if (at >= 4u) return;
    const uint2 quarter = uint2(at & 1u, at >> 1), b = tile * 2u + quarter;
    if (any(b >= blocksOf())) return;
    float3 low = 1.0, high = 0.0, narrow = 0.0, met = 0.0;
    for (uint q = 0; q < 16; ++q) {
        const uint i = inQuarter(quarter, q);
        low = min(low, three(i, groupLow)), high = max(high, three(i, groupHigh)), narrow += three(i, groupNarrow), met += three(i, groupMet);
    }
    const float3 width = select(met > 0.0, max(widthBy(narrow, met), 1e-6), float3(0.0));
    const uint3 seen = uint3(packSeen(low.x, high.x), packSeen(low.y, high.y) << 10, packSeen(low.z, high.z) << 20);
    const bool3 mine = those(lamps);
    Block o = {};
    if (of == Ends::First) o.seen = seen.x | seen.y | seen.z, o.guess = width, o.more = more;
    else {
        o = blockOf(readBack(blocks, int2(b)));
        if (of == Ends::More) o.width = select(mine && high - low > 2e-3, max(width, 1e-6), float3(0.0));
        else {
            const uint3 was = uint3(o.seen & 1023u, o.seen & 1023u << 10, o.seen & 1023u << 20), now = select(mine, seen, was);
            o.seen = now.x | now.y | now.z | (groupThrough != 0u ? kSeenThrough : 0u);
            o.guess = select(mine && met > 0.0, width, o.guess);
        }
    }
    write(blocks, int2(b), packBlock(o));
}

// A tile of which only few places are left has a group's 192 threads wait for those: they are asked one by one, 64 to a group from
// whichever tiles, and a word of `spare` for each of the tile's blocks and lamps takes the narrowest edge that they meet.
uint fewAt(uint2 tile) { return 3u * g.frame->room + g.frame->list + 16u * (tile.y * tilesOf().x + tile.x); }

// Whether a finished share says that the lamp is seen, and that something is in its way. Glass takes some of it everywhere.
uint2 finished(float share) { return uint2(share > 2e-3 ? 1u : 0u, share <= (g.frame->sheer != 0u ? 2e-3 : .998) ? 1u : 0u); }
#ifndef GLASS
// The finished light in the four pixels about a tile, three to a thread: an edge that goes by outside is felt inside.
void lookAbout(uint2 tile, uint at) {
    const uint lane = at & 63u, t = at >> 6;
    const uint2 in = t < 2u ? uint2(lane & 15u, (lane >> 4) + 12u * t) : uint2((lane & 3u) + (lane < 32u ? 0u : 12u), (lane >> 2 & 7u) + 4u);
    const int2 q = int2(tile * 8u + in) - 4;
    if (any(q < 0) || any(q >= int2(size())) || pixelAt(q).count == 0u) return;
    const uint asked = askedAt(q);
    const float3 v = lightOf(readBack(light, q));
    for (uint j = 0; j < g.frame->lamps; ++j) {
        if ((asked >> j & 1u) != 0u || v[j] >= .998) continue;  // all of it: or the lamp is behind the surface
        const uint2 says = finished(v[j]);
        InterlockedOr(groupLit, says.x << j), InterlockedOr(groupDark, says.y << j);
    }
}
// What the lists' heads hold before anything is listed.
void heads() {
    [ForceUnroll] for (uint k = 0; k <= kLone; ++k) g.tiles[4u * k + 1u] = g.tiles[4u * k + 2u] = 1u;
    g.own[1] = g.own[2] = g.own[kOwnThrough + 1u] = g.own[kOwnThrough + 2u] = g.own[kKeeps + 1u] = g.own[kKeeps + 2u] = 1u;
    g.own[kOwnGiven] = g.frame->list, g.own[kOwnGiven + 1u] = g.frame->room;
}
// Of a view that goes on: the light that is there already. `spare` is that node's here, by rows.
[shader("compute")]
[numthreads(8, 8, 1)]
void csBegin(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    id.y += 8u * firstRow();
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) heads();
    if (all(id.xy < size())) {
        const Pixel x = pixelAt(int2(id.xy));
        if (x.count > 1u) InterlockedMax(groupRest, x.more + x.count - 1u);
        write(light, int2(id.xy), g.spare[id.y * size().x + id.x]);
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csGather(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (!theTile(group.xy, at, id.xy)) return;
    const uint w = left().wordOf(id.xy);
    uint2 bits = uint2(g.tiles[w] | g.tiles[w + 2u] | g.tiles[w + 4u], g.tiles[w + 1u] | g.tiles[w + 3u] | g.tiles[w + 5u]);
    const uint many = countbits(bits.x) + countbits(bits.y);
    if (many > ((g.frame->knobs >> 8) != 0u ? g.frame->knobs >> 8 : 16u) || many > kFewRoom) {
        list(kWhole, id.xy);
        return;
    }
    list(kFew, id.xy);
    [ForceUnroll] for (uint k = 0; k < 13; ++k) g.spare[fewAt(id.xy) + k] = k < 12u ? ~0u : 0u;
    uint o;
    InterlockedAdd(g.tiles[4u * kLone + 3u], many, o);
    for (uint part = 0; part < 2; ++part)
        for (uint b = bits[part]; b != 0u; b &= b - 1u, ++o) {
            const uint2 p = id.xy * 8u + uint2(firstbitlow(b) & 7u, (firstbitlow(b) >> 3) + 4u * part);
            g.tiles[tileList(kLone) + o] = p.x | p.y << 16;
            if ((o & 63u) == 0u) InterlockedAdd(g.tiles[4u * kLone], 1u);
        }
}
// What is known of those tiles' blocks.
[shader("compute")]
[numthreads(4, 1, 1)]
void csFewKnown(uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (!inList(group.x, kFew, g.part)) return;
    const uint2 tile = tileAt(kFew, group.x), b = tile * 2u + uint2(at & 1u, at >> 1);
    if (any(b >= blocksOf())) return;
    Block o = {};
    [ForceUnroll] for (uint j = 0; j < 3; ++j) {
        const uint w = g.spare[fewAt(tile) + 3u * at + j];
        o.width[j] = w == ~0u ? 0.0 : max(asfloat(w), 1e-6);
    }
    o.seen = kNone * 0x100401u | (g.spare[fewAt(tile) + 12u] != 0u ? kSeenThrough : 0u), o.more = kAskedAll;
    write(blocks, int2(b), packBlock(o));
}
// One ray of each surface to each lamp.
[shader("compute")]
[numthreads(8, 8, 3)]
void csFirst(uint3 lane : SV_GroupThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    const uint j = lane.z;
    ShadowFrame* f = g.frame;
    bool any8;
    if (goesOn()) {
        any8 = inList(group.x, kWhole, g.part);
        if (any8) group.xy = tileAt(kWhole, group.x);
    } else {
        group.y += firstRow();
        any8 = all(group.xy < tilesOf());
        if (at == 0u && all(group.xy == 0u)) heads();
    }
    const uint2 id = group.xy * 8u + lane.xy;
    const bool here = any8 && all(id < size());
    const int2 p = int2(id);
    const uint asked = here ? askedAt(p) : 0u;
    Pixel x = {};
    if (here) x = pixelAt(p);
    begins(at, x.count);
    if (j == 0u && x.count > 1u) InterlockedMax(groupRest, x.more + x.count - 1u);
    if (goesOn() && any8) lookAbout(group.xy, at);
    GroupMemoryBarrierWithGroupSync();
    const uint most = max(groupMost, 1u);
    for (uint k = 0; k < most; ++k) {
        const uint index = k < x.count ? indexIn(x, k) : kFirstSurface;
        float light = 1.0, width = 0.0;
        if (k < x.count && j < f->lamps) {
            const Surface s = surfaceIn(x, p, k);
            const bool anew = (asked >> j & 1u) != 0u;
            if (!anew) light = lightOf(ownLight(p, index))[j];
            if (s.lit) {
                if (j == 0u && f->answers != 0u && answersLight(f, s)) InterlockedOr(groupAnswers, 1u);
                const Spot spot = spotOf(f, id, s);
                const bool mine = (lightsOf(f, s.triangle) >> j & 1u) != 0u;
                if (!everFaces(f, j, spot)) light = 1.0;
                else if (!anew) {
                    const uint2 says = finished(light);
                    InterlockedOr(groupLit, says.x << j), InterlockedOr(groupDark, says.y << j);
                    if (f->sheer == 0u) found(at, light, light);
                } else {
                    const uint share = shareOf(id);
                    Asked o = {};
                    ask<Asks::Both, true, true>(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, pointOf(share, firstOf(share, f->rays))), o);
                    if (o.glass) InterlockedOr(groupThrough, 1u << j);
                    // All but a sliver of the lamp is under the horizon: it gives nothing that shows, and to look closer
                    // there would cost a quarter more rays of their own.
                    if (o.sent > 0.0) {
                        light = o.arrived / o.sent, width = o.met > 0.0 ? widthBy(o.width, 1.0) : 0.0;
                        if (mine) {
                            found(at, light, light), metAt(at, width);
                            if (light > 0.0) InterlockedOr(groupLit, 1u << j);
                            else InterlockedOr(groupDark, 1u << j);
                        }
                    }
                }
            }
        }
        groupLight[at] = light, groupWidth[at] = width;
        GroupMemoryBarrierWithGroupSync();
        if (j == 0u && here && (asked != 0u && k < x.count || k == 0u && x.count == 0u && !goesOn()))
            keepLight(p, index, packLight(three(at, groupLight))), keepWidth(p, index, three(at, groupWidth));
        if (k + 1u < most) GroupMemoryBarrierWithGroupSync();
    }
    if (at == 0u && any8) {
        if (groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
        if (groupThrough != 0u) list(kThrough, group.xy, groupThrough);
    }
    if (any8) endsTile<Ends::First>(group.xy, at, 7u, goesOn() ? groupLit & groupDark | groupAnswers << 3 : groupAnswers << 3);
    else GroupMemoryBarrierWithGroupSync();
}
#else
// What clear glass lets by of a lamp's light, and how wide the edge is that it casts.
struct Lets { float by, width; bool any, met; };
Lets letsOf(ShadowFrame* f, uint j, Spot spot, uint share) {
    const uint first = firstOf(share, f->rays);
#ifdef MOVES
    // Of two rays each is of one half of the shutter; one is enough where all stands still.
    const uint rays = (f->sheer & 2u) != 0u || f->turning != 0u || spot.mover != 0u || spot.only < kMoments ? f->rays : 1u;
#else
    const uint rays = 1u;
#endif
    float sent = 0.0, past = 0.0, hit = 0.0, far = 0.0;
    for (uint t = 0; t < rays; ++t) {
        const CastPoint a = pointFor(f, j, spot, pointOf(share, t ^ first));
        const Spot then = spotThen(f, spot, momentOf(a));
        const float3 from = then.start(a.pixel);
        const CastLamp l = lampAt(f, j, a);
        const float side = sideTo(l, then);
        float weight;
        const float3 way = towards(l, from, a.lamp, then.normal * side, far, weight);
        if (weight <= 0.0) continue;
#ifdef MOVES
        const uint mask = 1u << momentOf(a);
#else
        const uint mask = f->mask;
#endif
        past += weight * letByClear(g.glass, f, l.inside, from + then.lift * side, above(way, then.flat * side), max(far - then.off, 0.0), mask, hit);
        sent += weight;
    }
    Lets o = { 1.0, 0.0, sent > 0.0, hit > 0.0 };
    if (o.any) o.by = past / sent;
    if (o.met) o.width = edgeOf(lampAt(f, j, pointFor(f, j, spot, pointOf(share, first))), hit, far);
    return o;
}
// What is translucent takes of those rays, in the tiles where one of them came by its box. `clear`: where all of it is clear (behind()
// of cpp/render/shadows/src/node.cpp), by a kernel that knows no images; and what the glass lets by is kept apart too, so that
// kernels without GLASS can ask all other rays (csRestBehind).
void throughTile<let clear : bool>(uint3 group, uint3 lane, uint at) {
    uint lamps = 0u, marks;
    uint2 tile = 0u;
    const bool any8 = inList(group.x, kThrough, g.part);
    if (any8) tile = tileAt(kThrough, group.x, lamps, marks);
    const uint2 id = tile * 8u + lane.xy;
    const uint j = lane.z;
    ShadowFrame* f = g.frame;
    const bool here = any8 && all(id < size());
    const int2 p = int2(id);
    const uint asked = here ? askedAt(p) : 0u;
    Pixel x = {};
    if (asked != 0u) x = pixelAt(p);
    begins(at, x.count);
    GroupMemoryBarrierWithGroupSync();
    for (uint k = 0; k < groupMost; ++k) {
        const uint index = k < x.count ? indexIn(x, k) : kFirstSurface;
        float light = 1.0, width = 0.0, by = 1.0;
        if (k < x.count && j < f->lamps) {
            const Surface s = surfaceIn(x, p, k);
            light = lightOf(ownLight(p, index))[j], width = widthOf(widthWordBack(p, index))[j];
            if (s.lit && (lamps & asked & 1u << j) != 0u) {
                const Spot spot = spotOf(f, id, s);
                if (everFaces(f, j, spot)) {
                    const uint share = shareOf(id), first = firstOf(share, f->rays);
                    const bool mine = (lightsOf(f, s.triangle) >> j & 1u) != 0u;
                    if (!clear) {
                        Asked o = {};
                        ask<Asks::Glass>(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, pointOf(share, first)), o, light > 0.0);
                        if (o.sent > 0.0) {
                            if (o.met > 0.0) {
                                light = o.arrived / o.sent, width = widthBy(o.width, o.met);
                                InterlockedOr(groupThrough, 1u);
                            }
                            if (mine) found(at, light, light), metAt(at, width);
                        }
                    } else {
                        const Lets o = letsOf(f, j, spot, share);
                        if (o.any) {
                            by = o.by;
                            if (o.met) {
                                InterlockedOr(groupThrough, 1u);
                                if (light > 0.0) width = o.width;
                            }
                            light *= by;
                            if (mine) found(at, light, light), metAt(at, width);
                        }
                    }
                }
            }
        }
        groupLight[at] = light, groupWidth[at] = width, groupThird[at] = by;
        GroupMemoryBarrierWithGroupSync();
        if (j == 0u && k < x.count) {
            keepLight(p, index, packLight(three(at, groupLight))), keepWidth(p, index, three(at, groupWidth));
            if (clear && (index == kFirstSurface || roomFor(index))) g.spare[letsAt(p, index)] = packLight(three(at, groupThird));
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (any8) endsTile<Ends::Glass>(tile, at, lamps);
    else GroupMemoryBarrierWithGroupSync();
}
[shader("compute")]
[numthreads(8, 8, 3)]
void csThrough(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { throughTile<false>(group, lane, at); }
[shader("compute")]
[numthreads(8, 8, 3)]
void csClear(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { throughTile<true>(group, lane, at); }
#endif

// The single places, by their own rays all at once. `glass`: what clear glass takes of what they found.
void edgeAt(int2 p, uint lamp, float width) {
    const uint2 q = uint2(p) >> 2 & 1u;
    if (width > 0.0) InterlockedMin(g.spare[fewAt(uint2(p) / 8u) + 3u * (q.x + 2u * q.y) + lamp], asuint(width));
}
void few<let glass : bool>(uint3 group, uint3 lane, uint at) {
    const uint n = 64u * (group.x + g.part.x) + lane.x, j = lane.z;
    const bool here = n < g.tiles[4u * kLone + 3u];
    ShadowFrame* f = g.frame;
    int2 p = 0;
    Pixel x = {};
    uint asked = 0u;
    if (here) {
        const uint w = g.tiles[tileList(kLone) + n];
        p = int2(w & 0xffffu, w >> 16), x = pixelAt(p), asked = askedAt(p);
    }
    begins(at, x.count);
    GroupMemoryBarrierWithGroupSync();
    const uint share = shareOf(uint2(p));
    for (uint k = 0; k < groupMost; ++k) {
        const uint index = k < x.count ? indexIn(x, k) : kFirstSurface;
        float light = 1.0, third = glass ? 1.0 : kUnknown;
        if (k < x.count && j < f->lamps) {
            const Surface s = surfaceIn(x, p, k);
            light = lightOf(ownLight(p, index))[j];
            if ((asked >> j & 1u) != 0u) {
                const Spot spot = spotOf(f, uint2(p), s);
                if (!s.lit || !everFaces(f, j, spot)) light = 1.0;
#ifdef GLASS
                else if (glass) {
                    const Lets o = letsOf(f, j, spot, share);
                    third = o.by;
                    if (o.met) {
                        InterlockedOr(g.spare[fewAt(uint2(p) / 8u) + 12u], 1u);
                        if (light > 0.0) edgeAt(p, j, o.width);
                    }
                    light *= third;
                }
#endif
                else {
                    Asked o = {};
                    for (uint t = 0; t < f->rays; ++t) ask<Asks::Both, true, true>(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, pointOf(share, t)), o);
                    light = o.sent > 0.0 ? o.arrived / o.sent : 1.0;
                    if (o.sent > 0.0) third = o.sent / float(f->rays);
                    if (o.met > 0.0) edgeAt(p, j, widthBy(o.width, o.met));
#ifdef GLASS
                    if (o.glass) InterlockedOr(g.spare[fewAt(uint2(p) / 8u) + 12u], 1u);
#endif
                }
            }
        }
        groupLight[at] = light, groupThird[at] = third;
        GroupMemoryBarrierWithGroupSync();
        if (j == 0u && k < x.count) {
            keepLight(p, index, packLight(three(at, groupLight)));
            if (!glass) keepWord(p, index, packWidth(three(at, groupThird)) | kWeighs);
            else if (index == kFirstSurface || roomFor(index)) g.spare[letsAt(p, index)] = packLight(three(at, groupThird));
        }
        GroupMemoryBarrierWithGroupSync();
    }
}
[shader("compute")]
[numthreads(64, 1, 3)]
void csFew(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { few<false>(group, lane, at); }
#ifdef GLASS
[shader("compute")]
[numthreads(64, 1, 3)]
void csFewClear(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { few<true>(group, lane, at); }
#endif

// A window of few pixels holds few points: 32 of two rays each, where an edge is some ten pixels wide, and what those are
// uneven by shows as dots along it. Such a tile asks all four. In pixels, what weightAt lets into the window of one lamp's edge.
// So does one with a surface that answers light by colours of its own: under the step between two of them what two rays leave
// uneven flickers as the shadow slides.
static const float kHoldsEnough = 40.0;
float windowOf(float width, float2 side, float2 part) {
    const float2 v = clamp(width * part * .5 / max(side, 1e-9), 1.0, 8.0);
    return v.x * v.y;
}
// Whether a tile's edges, as its first rays found them, are mostly so narrow.
bool fewIn(uint2 tile, uint lamps) {
    ShadowFrame* f = g.frame;
    uint few = 0u, meets = 0u;
    for (uint q = 0; q < 4; ++q) {
        const uint2 b = tile * 2u + uint2(q & 1u, q >> 1);
        if (any(b >= blocksOf())) continue;
        const float3 width = blockOf(read(blocks, int2(b))).guess;
        const uint2 id = min(b * 4u + 2u, size() - 1u);
        const Pixel x = pixelAt(int2(id));
        if (x.count == 0u || !any(those(lamps) && width > 0.0)) continue;
        const Spot spot = spotOf(f, id, surfaceIn(x, int2(id), 0u));
        const float2 side = float2(length(spot.across), length(spot.down));
        const float3 row = partOf(spot.at, spot.across / side.x), column = partOf(spot.at, spot.down / side.y);
        for (uint j = 0; j < f->lamps; ++j)
            if ((lamps >> j & 1u) != 0u && width[j] > 0.0) ++meets, few += windowOf(width[j], side, float2(row[j], column[j])) < kHoldsEnough ? 1u : 0u;
    }
    return 2u * few > meets;
}
// 256 first rays in a tile and about it say which lamps it needs more of, and how many.
[shader("compute")]
[numthreads(8, 8, 1)]
void csNeed(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (!theTile(group.xy, at, id.xy)) return;
    const int2 b = int2(id.xy) * 2, last = int2(blocksOf()) - 1;
    uint3 low = kNone, high = 0u;
    uint marks = 0u, here = 0u, says = 0u;
    for (int y = -1; y <= 2; ++y)
        for (int x = -1; x <= 2; ++x) {
            const Block o = blockAt(clamp(b + int2(x, y), 0, last));
            const uint w = o.seen;
            const uint3 v = uint3(w & 1023u, w >> 10 & 1023u, w >> 20 & 1023u);
            marks |= w;
            if (x == 0 && y == 0) here = w, says = o.more;
            low = min(low, v), high = max(high, select(v == kNone, uint3(0u), v));
        }
    // Two shares a thousandth apart are one that was rounded two ways.
    const uint lamps = bitsOf(low != kNone && (high == kDiffer || high > low + 2u)) | says & 7u;
    if (lamps == 0u || (says & kAskedAll) != 0u) return;
    const bool all4 = g.frame->rays < kEach && ((says & 8u) != 0u || (g.frame->knobs & 1u) == 0u && fewIn(id.xy, lamps));
    list((marks & kSeenThrough) != 0u ? kNeedThrough : kNeed, id.xy, lamps, ((here & kSeenThrough) != 0u ? kMarked : 0u) | (all4 ? kAll : 0u));
}

#ifdef GLASS
static const uint kNeedHere = kNeedThrough;
#else
static const uint kNeedHere = kNeed;
#endif
// The other rays of the tiles that need more. The word of `width` then says how much light a surface's rays stand for.
// `behind`: of tiles that have glass about them, by a kernel that asks what is opaque and takes the glass's part from csClear.
void restTile<let behind : bool>(uint3 group, uint3 lane, uint at) {
    const uint of = behind ? kNeedThrough : kNeedHere;
    uint lamps = 0u, marks = 0u;
    uint2 tile = 0u;
    const bool any8 = inList(group.x, of, g.part);
    if (any8) tile = tileAt(of, group.x, lamps, marks);
    const uint2 id = tile * 8u + lane.xy;
    const uint j = lane.z;
    const bool some = behind && (marks & kMarked) != 0u, here = any8 && all(id < size());
    ShadowFrame* f = g.frame;
    const uint rays = (marks & kAll) != 0u ? kEach : f->rays;
    const int2 p = int2(id);
    const uint asked = here ? askedAt(p) : 0u;
    Pixel x = {};
    if (here) x = pixelAt(p);
    begins(at, x.count);
    GroupMemoryBarrierWithGroupSync();
    for (uint k = 0; k < groupMost; ++k) {
        const uint index = k < x.count ? indexIn(x, k) : kFirstSurface;
        float light = 1.0, weight = kUnknown;
        if (k < x.count && j < f->lamps) {
            const Surface s = surfaceIn(x, p, k);
            light = lightOf(ownLight(p, index))[j];
            if (s.lit && (lamps >> j & 1u) != 0u) {
                if ((asked >> j & 1u) == 0u) {
                    if (f->sheer == 0u) found(at, light, light);
                } else if ((lightsOf(f, s.triangle) >> j & 1u) != 0u) {
                    const Spot spot = spotOf(f, id, s);
                    if (everFaces(f, j, spot)) {
                        const uint share = shareOf(id), first = firstOf(share, f->rays);
                        const float width0 = widthOf(widthWordBack(p, index))[j], lets = letsPast(p, index, some)[j];
                        Asked o = {};
                        {   // the first ray, as csFirst found it
                            const CastPoint a = pointFor(f, j, spot, pointOf(share, first));
                            const Spot then = spotThen(f, spot, momentOf(a));
                            float far, weight;
                            const CastLamp l = lampAt(f, j, a);
                            towards(l, then.start(a.pixel), a.lamp, then.normal * sideTo(l, then), far, weight);
                            if (weight > 0.0) o.arrived = weight * (behind ? (light > 0.0 ? 1.0 : 0.0) : light), o.sent = weight, o.width = width0 > 0.0 ? narrowness(width0) : 0.0, o.met = width0 > 0.0 ? 1.0 : 0.0;
                        }
                        for (uint t = 1; t < rays; ++t) ask(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, pointOf(share, t ^ first)), o);
                        if (o.sent > 0.0) light = o.arrived / o.sent * lets, weight = o.sent / float(rays);
                        if (o.met > 0.0) metAt(at, widthBy(o.width, o.met));
                        found(at, light, light);
                    }
                }
            }
        }
        groupLight[at] = light, groupThird[at] = weight;
        GroupMemoryBarrierWithGroupSync();
        if (j == 0u && k < x.count && asked != 0u)
            keepLight(p, index, packLight(three(at, groupLight))), keepWord(p, index, packWidth(three(at, groupThird)) | kWeighs | (rays > 2u ? kFour : 0u));
        GroupMemoryBarrierWithGroupSync();
    }
    if (any8) endsTile<Ends::More>(tile, at, lamps);
    else GroupMemoryBarrierWithGroupSync();
}
[shader("compute")]
[numthreads(8, 8, 3)]
void csRest(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { restTile<false>(group, lane, at); }
#ifndef GLASS
[shader("compute")]
[numthreads(8, 8, 3)]
void csRestBehind(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { restTile<true>(group, lane, at); }
#endif

[shader("compute")]
[numthreads(8, 8, 1)]
void csEdges(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (!theTile(group.xy, at, id.xy)) return;
    const int2 b = int2(id.xy) * 2, last = int2(blocksOf()) - 1;
    bool here = false, near = false;
    for (int y = -3; y <= 4; ++y)
        for (int x = -1; x <= 2; ++x)
            if (any(blockAt(clamp(b + int2(x, y), 0, last)).width > 0.0)) {
                near = true;
                if (y >= -1 && y <= 2) here = true;
            }
    if (here) list(kEdge, id.xy);
    if (near) list(kNear, id.xy);
}

// The edges' width at a pixel: between the four blocks about it, of those that have an edge.
float3 widthNear(int2 p) {
    const int2 t = (p - 2) >> 2, last = int2(blocksOf()) - 1;
    float3 sum = 0.0, all = 0.0;
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x) {
            const int2 q = clamp(t + int2(x, y), 0, last);
            const float2 d = 1.0 - abs((float2(p) + .5) / 4.0 - (float2(q) + .5));
            const float3 v = blockAt(q).width, w = max(d.x * d.y, 1e-3) * select(v > 0.0, float3(1.0), float3(0.0));
            sum += w * narrowness(v), all += w;
        }
    return select(all > 0.0, widthBy(sum, all), float3(0.0));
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

static const uint kFirstOwn = 4u;  // of a surface's own
static const uint kCalm = 16u;     // rays that all agree are enough to ask no more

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

// How many rays a surface's own share stands for.
float3 raysFor(uint word) { return select((word & kWeighs) != 0u && widthOf(word) > 2e-6, float3((word & kFour) != 0u ? 4.0 : 2.0), float3(1.0)); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csAcross(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    if (!inList(group.x, kNear, g.part)) return;
    const uint2 id = tileAt(kNear, group.x) * 8u + lane.xy;
    if (any(id >= size())) return;
    const int2 p = int2(id);
    const bool3 asked = those(askedAt(p));
    if (!any(asked)) return;
    const float3 width = widthNear(p);
    const Pixel x = pixelAt(p);
    for (uint k = 0; k < max(x.count, 1u); ++k) {
        const uint index = indexIn(x, k);
        Row o = { lightOf(keptLight(p, index)), float3(kEven), 0u, 0u };
        if (x.count > 0u && any(width > 0.0)) {
            float2 side;
            float3 along[2];
            const Plane m = planeOf(id, keyIn(x, k), side, along);
            const Reach r = reachOf(width * along[0], side.x);
            // A neighbour without a weight is taken as this surface; and where this one has none, all count alike: a weight is
            // an amount of light, which goes with the lamp's distance, and says nothing beside a number that is none.
            const uint word = widthWord(p, index);
            const float3 known = weighs(word, 0.0), mine = select(known > 0.0, known, float3(1.0));
            float3 all = 2.0 * mine * raysFor(word), sum = o.light * all, kept = o.light, low = o.light, high = o.light;
            o.rays = raysFor(word);
            const int far = any(r.nine > 0.0) ? 4 : 2;
            for (int t = -far; t <= far; ++t) {
                const int2 q = p + int2(t, 0);
                if (t == 0 || q.x < 0 || q.x >= int(size().x)) continue;
                uint near;
                float w;
                if (!matching(m, q, near, w)) continue;
                const bool3 anew = those(askedAt(q));
                const uint theirs = any(anew) ? widthWord(q, near) : 0u;
                const float3 c = w * weightAt(r, abs(t)) * select(anew, raysFor(theirs), float3(kFinished)), v = lightOf(keptLight(q, near)), of = c * select(known > 0.0 && anew, weighs(theirs, mine), mine);
                sum += v * of, all += of, o.rays += .5 * c;
                if (abs(t) <= 2) low = min(low, v), high = max(high, v), ++o.many;
            }
            o.light = select(asked, sum / all, kept), o.rays = select(asked, o.rays, float3(kFinished)), o.differ = bitsOf(high - low > 2e-3);
        }
        keepRow(p, index, o);
    }
}

// The filter's second pass; and which surfaces ask for themselves, since too few rays lie in their window: too few neighbours are on
// them, or an edge is too narrow to share.
static const float kEven = 8.0;  // of a row about which there is no edge
[shader("compute")]
[numthreads(8, 8, 1)]
void csDown(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    if (!inList(group.x, kEdge, g.part)) return;
    const uint2 id = tileAt(kEdge, group.x) * 8u + lane.xy;
    if (group.x == 0u && all(lane.xy == 0u)) [ForceUnroll] for (uint t = 0; t < 5; ++t) g.own[kOwnSaid + t] = g.tiles[4u * t];
    if (any(id >= size())) return;
    ShadowFrame* f = g.frame;
    const int2 p = int2(id);
    const uint asked = askedAt(p);
    const float3 width = widthNear(p);
    if (asked == 0u || !any(width > 0.0)) return;
    const Pixel x = pixelAt(p);
    for (uint k = 0; k < x.count; ++k) {
        const uint index = indexIn(x, k);
        const Row row = rowAt(p, index);
        float2 side;
        float3 along[2];
        const Plane m = planeOf(id, keyIn(x, k), side, along);
        const Reach r = reachOf(width * along[1], side.y);
        // Rows are means of many rays, whose own weights differ too little to matter.
        float3 all = 2.0, sum = row.light * 2.0, low = row.light, high = row.light, rays = row.rays;
        uint many = 1u + row.many;
        const int far = any(r.nine > 0.0) ? 4 : 2;
        for (int t = -far; t <= far; ++t) {
            const int2 q = p + int2(0, t);
            if (t == 0 || q.y < 0 || q.y >= int(size().y)) continue;
            uint near;
            float w;
            if (!matching(m, q, near, w)) continue;
            const Row o = rowAt(q, near);
            const float3 c = w * weightAt(r, abs(t));
            sum += o.light * c, all += c, rays += .5 * c * o.rays;
            if (abs(t) <= 2) low = min(low, o.light), high = max(high, o.light), ++many;
        }
        const float3 light = select(those(asked), sum / all, row.light);
        keepLight(p, index, packLight(light));

        bool3 asks = those(asked) && width > 0.0 && rays < float((f->knobs & 4u) != 0u ? 8u : f->own);
        if (!any(asks)) continue;
        asks = asks && those(lightsOf(f, surfaceIn(x, p, k).triangle));
        uint marks = 0u;
        for (int b = 0; b < 9; ++b) marks |= blockAt(clamp((p >> 2) + int2(b % 3, b / 3) - 1, 0, int2(blocksOf()) - 1)).seen;
        if ((f->knobs & 2u) != 0u || many * f->rays >= kCalm) asks = asks && (high - low > 2e-3 || those(row.differ));
        if (!any(asks)) continue;
        const bool some = (blockAt(p >> 2).seen & kSeenThrough) != 0u;
        uint o, n;
        InterlockedAdd(g.own[kKeeps + kOwnCount], 1u, o);
        if (o >= f->list) continue;
        if ((o & 63u) == 0u) InterlockedAdd(g.own[kKeeps], 1u);
        const uint to = kOwnHead + 2u * o, left = bitsOf(asks), head = (marks & kSeenThrough) != 0u ? kOwnThrough : 0u;
        g.own[to] = id.x | id.y << 16, g.own[to + 1u] = k | (some ? 1u << 7 : 0u) | bitsOf(high - low > .3 && width < 2.0 * max(side.x, side.y)) << 8;
        g.spare[asksAt(o)] = packLight(select(asks, float3(0.0), light));
        InterlockedAdd(g.own[kOwnSaid + 5u], countbits(left));
        InterlockedAdd(g.own[head + kOwnCount], countbits(left), n);
        for (uint j = 0; j < f->lamps; ++j) {
            if ((left >> j & 1u) == 0u) continue;
            if (opensGroup(n)) InterlockedAdd(g.own[head], 1u);
            g.own[queueAt(head != 0u, n)] = o | j << 30;
            ++n;
        }
    }
}
// The queue of lamps, after the surfaces' two words each: where it is and which of its pixel's; and whether glass is about it, and of which
// lamps an edge there is narrower than two pixels. From the front those that ask what is opaque alone, and from the back those that
// ask what is translucent too.
uint queueAt(bool back, uint n) { return kOwnHead + 2u * g.frame->list + (back ? 3u * g.frame->list - 1u - n : n); }

// The light of one that asks for itself, in which each lamp asked puts its own part: in `spare`, after the others'.
uint asksAt(uint n) { return 3u * g.frame->room + n; }

// Of a surface that asks for itself each lamp is a turn of its own, so that no thread asks all three one after another. Some are done
// after four rays and some after 64: a thread takes the next as it ends with one, and asks one ray a turn. Where the pass is in
// parts, `part` says how far into the queue the threads of one go: each may take one past it, and leaves none.
// `behind`: as in restTile.
void ownRays<let behind : bool>() {
    ShadowFrame* f = g.frame;
#ifdef GLASS
    const bool back = true;
#else
    const bool back = behind;
#endif
    const uint many = g.own[(back ? kOwnThrough : 0u) + kOwnCount], until = (g.part.y & 1u) != 0u ? g.part.x : ~0u;
    uint next = 0u, j = 0u, asked = 0u, asks = 0u, all = 0u, to = 0u;
    bool every = false;  // few that agree say too little
    Spot spot = {};
    float light = 0.0, lets = 1.0;
    Asked o = {}, by = {};
    for (;;) {
        if (asked == all) {
            if (next >= until) break;
            InterlockedAdd(g.tiles[kTurn + (back ? 1u : 0u)], 1u, next);
            if (next >= many) break;
            const uint word = g.own[queueAt(back, next)];
            j = word >> 30, to = asksAt(word & 0x3fffffffu);
            const uint one = kOwnHead + 2u * (word & 0x3fffffffu), at = g.own[one], what = g.own[one + 1u];
            const int2 p = int2(at & 0xffffu, at >> 16);
            const Pixel x = pixelAt(p);
            const Surface s = surfaceIn(x, p, what & 3u);
            spot = spotOf(f, uint2(p), s), light = lightOf(ownLight(p, s.index))[j];
            if (behind) lets = letsPast(p, s.index, (what >> 7 & 1u) != 0u)[j];
            if (!s.lit || !everFaces(f, j, spot)) {
                InterlockedOr(g.spare[to], uint(light * 1023.0 + .5) << (10u * j));
                continue;
            }
            widen(p, x, what & 3u, s, spot.within);
            // An edge narrower than two pixels that cuts off a tenth of this one meets none of the first four: all of them there.
            every = (what >> (8u + j) & 1u) != 0u, asks = f->own;
            all = asks + (back && !behind ? f->apart : 0u);
            asked = 0u, o = {}, by = {};
        }
        const CastPoint a = pointAt(f, pointsFor(f->lamp[j]), (asked < asks ? asked : asked - asks) & (kPoints - 1u), spot);
#ifdef GLASS
        if (f->apart != 0u) {  // the glass's part by a few rays, after the others
            if (asked < asks) ask<Asks::Opaque, false>(g.scene, g.glass, f, j, spot, a, o);
            else ask<Asks::Glass>(g.scene, g.glass, f, j, spot, a, by);
        } else
#endif
        ask<Asks::Both, false>(g.scene, g.glass, f, j, spot, a, o);
        ++asked;
        // Behind glass a surface that had no light isn't settled by four rays, which would leave dark pixels where it sees its lamp
        // past an edge; and what the share of the light was rounded by is allowed for.
        if (asked < asks && !every && settledBy(asked, o, behind ? light / max(lets, 1e-3) + 2e-3 : light, all != asks)) asked = asks;
        if (asked == asks && o.arrived == 0.0) asked = all;  // nothing for the glass to take from
        if (asked < all) continue;
        if (by.sent > 0.0) o.arrived *= by.arrived / by.sent;
        InterlockedOr(g.spare[to], uint(saturate(o.sent > 0.0 ? o.arrived / o.sent * lets : 1.0) * 1023.0 + .5) << (10u * j));
    }
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwn() { ownRays<false>(); }
#ifndef GLASS
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnBehind() { ownRays<true>(); }

[shader("compute")]
[numthreads(64, 1, 1)]
void csKeep(uint3 id : SV_DispatchThreadID) {
    id.x += 64u * g.part.x;
    if (id.x >= min(g.own[kKeeps + kOwnCount], g.frame->list)) return;
    const uint to = kOwnHead + 2u * id.x, at = g.own[to];
    const int2 p = int2(at & 0xffffu, at >> 16);
    keepLight(p, indexIn(pixelAt(p), g.own[to + 1u] & 3u), g.spare[asksAt(id.x)]);
}
#endif

// The same for a second view, whose list from_first.slang writes, of surfaces with all of their lamps: few, and nothing is shared after.
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnAgain() {
    ShadowFrame* f = g.frame;
    const uint many = min(g.own[kOwnCount], f->list);
    uint next = 0u, index = 0u, left = 0u, j = 0u, asked = 0u;
    int2 p = 0;
    Spot spot = {};
    float3 light = 0.0;
    Asked o = {}, by = {};
    for (;;) {
        if (left == 0u) {
            InterlockedAdd(g.tiles[kTurn], 1u, next);
            if (next >= many) break;
            const uint at = g.own[kOwnHead + 2u * next], what = g.own[kOwnHead + 2u * next + 1u];
            p = int2(at & 0xffffu, at >> 16);
            const Pixel x = pixelAt(p);
            const Surface s = surfaceIn(x, p, what & 3u);
            if (!s.lit) continue;
            index = s.index, spot = spotOf(f, uint2(p), s), light = lightOf(ownLight(p, s.index));
            widen(p, x, what & 3u, s, spot.within);
            for (uint k = 0; k < f->lamps; ++k) if ((what >> (2u + k) & 1u) != 0u && everFaces(f, k, spot)) left |= 1u << k;
            if (left == 0u) continue;
            j = firstbitlow(left), asked = 0u, o = {}, by = {};
        }
        const uint asks = f->own;
        const CastPoint a = pointAt(f, pointsFor(f->lamp[j]), (asked < asks ? asked : asked - asks) & (kPoints - 1u), spot);
        uint all = asks;
#ifdef GLASS
        if (f->apart != 0u) {
            if (asked < asks) ask<Asks::Opaque, false>(g.scene, g.glass, f, j, spot, a, o);
            else ask<Asks::Glass>(g.scene, g.glass, f, j, spot, a, by);
            all += f->apart;
        } else
#endif
        ask<Asks::Both, false>(g.scene, g.glass, f, j, spot, a, o);
        ++asked;
        if (asked < asks && settledBy(asked, o, light[j], all != asks)) asked = asks;
        if (asked == asks && o.arrived == 0.0) asked = all;
        if (asked < all) continue;
        if (by.sent > 0.0) o.arrived *= by.arrived / by.sent;
        light[j] = o.sent > 0.0 ? o.arrived / o.sent : 1.0;
        left &= left - 1u, j = firstbitlow(left), asked = 0u, o = {}, by = {};
        if (left == 0u) keepLight(p, index, packLight(light));
    }
}
