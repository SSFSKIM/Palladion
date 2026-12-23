// How much of up to three lamps arrives at each surface of each pixel, by rays that neighbours share (shadows.h says what
// goes in and comes out; perf/tools/shadows has the study, its numbers and what was tried and left out).
//
// A lamp is asked at 64 points. A pixel asks a few of them, its neighbours in a block of 4 x 4 the others, and a small
// filter along the surface puts them together; where an edge is wide it reaches over four blocks, whose 256 points are all
// different. The pattern repeats every 8 pixels and is the same in every frame, so nothing here reads another frame and
// nothing boils.
//
//   csFirst   one ray a surface and lamp, over the whole picture; each 4 x 4's word of which lamps some ray reached and some
//             missed. Or csFirstHalf, for every other pixel
//   csNeed    the tiles of 8 x 8 where first rays near by disagree
//   csRest    the other rays there, and how wide the edges are, by 4 x 4
//   csEdges   the tiles near an edge; and a second list one step taller, for the pass across that feeds the pass down
//   csAlone   the surfaces that too few neighbours lie on, or whose edge is too narrow to share. It only lists: writing
//             here would make the answer hang on which thread came first
//   csOwn     their own rays
//   csAcross, csDown   the filter
//
// Rules, each of which cost a day in the study. A neighbour belongs by its plane and normal, never by depth. An edge's width
// is learned by 4 x 4 and not by pixel: one whose own rays all pass knows no width and would stay a bright dot. The first
// of a pixel's points turns from pixel to pixel, since those in a row visit the lamp's quarters in turn.
#include "../tier1/half16.slang"
#include "trace.slang"

struct Push<Lights, Edges> {
    ShadowFrame* frame;
    uint* tiles;   // three lists of tiles: their dispatches' arguments, in 16 words, and then the lists one after another
    uint* own;     // the surfaces that ask for themselves. 8 words first: arguments, count, the most of `rest` that any pixel
                   // names, and from kOwnGiven the room for each of these two; then two words a surface
    uint* rest;    // of a pixel's other surfaces, by Surface::index: the light
    uint* spare;   // of the same: the light between the two passes of the filter, and what `width` is of a first; two words each
    uint4* others;  // Surfaces::rest
    // Textures, as a pass has them: to read alone, or to write.
    Lights light;    // the lamps' shares
    Lights between;  // the same between the filter's two passes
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
// groups of its list. Where such a part begins stands in the handle of a texture that the pass has none of; and beside
// it 1 where the groups are not the list's own number (rays/parts.h), so that some have nothing to do.
uint firstRow() { return g.between.x; }  // csFirst's and csFirstHalf's
bool inList(inout uint group, uint which) {
    group += g.seen.x;
    return g.seen.y == 0u || group < g.tiles[4u * which];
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

static const uint kTileHead = 16u, kOwnHead = 8u;
static const uint kNeed = 0u, kEdge = 1u, kNear = 2u;  // the lists of tiles, their arguments 4 words each
static const uint kOwnCount = 3u, kOwnRest = 4u, kOwnGiven = 6u;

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
// Three widths as the upper bits of halves, 11, 11 and 10; more than none stays so.
uint packWidth(float3 w) {
    const uint3 h = uint3(f2h(w.x), f2h(w.y), f2h(w.z)) >> uint3(4u, 4u, 5u);
    const uint3 u = select(w > 0.0, max(h, uint3(1u)), uint3(0u));
    return u.x | u.y << 11 | u.z << 22;
}
float3 widthOf(uint w) { return float3(h2f((w & 2047u) << 4), h2f((w >> 11 & 2047u) << 4), h2f((w >> 22) << 5)); }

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
uint firstOf(uint share, uint rays) { return (share ^ share >> 2) & (rays - 1u); }

// What a 4 x 4's first rays found of a lamp: the one share that all of them did, 0 to kSame - 1; that they differ; or that
// none was asked. Behind glass, too, most of a picture finds one share everywhere, and needs no more.
static const uint kSame = 1021u, kDiffer = 1022u, kNone = 1023u;
uint packSeen(float low, float high) { return low > high ? kNone : high - low > 2e-3 ? kDiffer : min(uint(low * float(kSame - 1u) + .5), kSame - 1u); }

groupshared uint groupRest;
groupshared float3 groupLow[64], groupHigh[64], groupWidth[64], groupMet[64];

uint inQuarter(uint2 quarter, uint q) { return quarter.x * 4u + (q & 3u) + (quarter.y * 4u + (q >> 2)) * 8u; }
void lowHigh(uint2 quarter, out float3 low, out float3 high) {
    low = 1.0, high = 0.0;
    for (uint q = 0; q < 16; ++q) low = min(low, groupLow[inQuarter(quarter, q)]), high = max(high, groupHigh[inQuarter(quarter, q)]);
}

void begin(uint2 id) {
    if (any(id != 0u)) return;
    [ForceUnroll] for (uint k = 0; k < 3; ++k) g.tiles[4u * k + 1u] = g.tiles[4u * k + 2u] = 1u;
    g.own[1] = g.own[2] = 1u;
    g.own[kOwnGiven] = g.frame->list, g.own[kOwnGiven + 1u] = g.frame->room;
}
// The first ray of each of a pixel's surfaces to each lamp, and what they found; of nothing: low > high.
void firstRays(uint2 id, Pixel x, out float3 low, out float3 high) {
    ShadowFrame* f = g.frame;
    const int2 p = int2(id);
    low = 1.0, high = 0.0;
    if (x.count > 1u) InterlockedMax(groupRest, x.more + x.count - 1u);
    const uint share = shareOf(id), k0 = share * f->rays + firstOf(share, f->rays);
    if (x.count == 0u) write(light, p, packLight(1.0)), write(width, p, 0u);
    for (uint k = 0; k < x.count; ++k) {
        const Surface s = surfaceIn(x, p, k);
        float3 light = 1.0, width = 0.0;
        if (s.lit) {
            const Spot spot = spotOf(f, id, s);
            for (uint j = 0; j < f->lamps; ++j) {
                if (!everFaces(f, j, spot)) continue;
                Asked o = {};
                ask(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, k0), o);
                // All but a sliver of the lamp is under the horizon: it gives nothing that shows, and to look closer
                // there would cost a quarter more rays of their own.
                if (o.sent <= 0.0) continue;
                light[j] = o.arrived / o.sent;
                width[j] = o.width;
                low[j] = min(low[j], light[j]), high[j] = max(high[j], light[j]);
            }
        }
        keepLight(p, s.index, packLight(light));
        if (k == 0u) write(width, p, packWidth(width));
        else if (roomFor(s.index)) g.spare[2u * s.index + 1u] = packWidth(width);
    }
}
// Of a quarter of the tile; `wants`: the lamps that some surface of it faces and nobody has asked.
void tell(uint2 tile, uint2 quarter, uint wants) {
    float3 low, high;
    lowHigh(quarter, low, high);
    const uint2 b = tile * 2u + quarter;
    if (any(b >= blocks())) return;
    const uint3 seen = uint3(packSeen(low.x, high.x), packSeen(low.y, high.y), packSeen(low.z, high.z));
    const uint3 told = select(seen == kNone && (uint3(wants) >> uint3(0u, 1u, 2u) & 1u) != 0u, uint3(kDiffer), seen);
    write(seen, int2(b), told.x | told.y << 10 | told.z << 20), setEdge(int2(b), 0.0);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csFirst(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    group.y += firstRow(), id.y += 8u * firstRow();
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    begin(id.xy);
    float3 low = 1.0, high = 0.0;
    if (all(id.xy < size())) firstRays(id.xy, pixelAt(int2(id.xy)), low, high);
    groupLow[at] = low, groupHigh[at] = high;
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
    if (at < 4u) tell(group.xy, uint2(at & 1u, at >> 1), 0u);
}

// The same with a ray for every other pixel alone, as on a chessboard. One between takes the share that all rays of its
// 4 x 4 found, if they found one; else its tile needs more, and csRest asks this one too. A pixel of several surfaces always
// asks: thin things are such.
bool skipped(uint2 id) { return ((id.x ^ id.y) & 1u) != 0u; }
groupshared uint groupWants[4];
[shader("compute")]
[numthreads(4, 8, 1)]
void csFirstHalf(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    group.y += firstRow();
    if (at == 0u) groupRest = 0u;
    if (at < 4u) groupWants[at] = 0u;
    GroupMemoryBarrierWithGroupSync();
    begin(group.xy * 32u + at);
    const uint2 pair = uint2(lane.x * 2u, lane.y), asks = uint2(pair.x + (lane.y & 1u), pair.y), waits = uint2(pair.x + 1u - (lane.y & 1u), pair.y);
    const uint2 id = group.xy * 8u + asks, other = group.xy * 8u + waits, quarter = waits / 4u;
    float3 low = 1.0, high = 0.0;
    if (all(id < size())) firstRays(id, pixelAt(int2(id)), low, high);
    groupLow[asks.x + 8u * asks.y] = low, groupHigh[asks.x + 8u * asks.y] = high;
    low = 1.0, high = 0.0;
    uint faced = 0u;
    bool open = false;
    if (all(other < size())) {
        const Pixel x = pixelAt(int2(other));
        if (x.count != 1u) firstRays(other, x, low, high);
        else {
            open = true;
            const Surface s = surfaceIn(x, int2(other), 0u);
            if (s.lit) {
                const Spot spot = spotOf(g.frame, other, s);
                for (uint j = 0; j < g.frame->lamps; ++j)
                    if (everFaces(g.frame, j, spot)) faced |= 1u << j;
                if (faced != 0u) InterlockedOr(groupWants[quarter.x + 2u * quarter.y], faced);
            }
        }
    }
    groupLow[waits.x + 8u * waits.y] = low, groupHigh[waits.x + 8u * waits.y] = high;
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
    if (at < 4u) tell(group.xy, uint2(at & 1u, at >> 1), groupWants[at]);
    if (!open) return;
    lowHigh(quarter, low, high);
    const bool3 takes = low <= high && (uint3(faced) >> uint3(0u, 1u, 2u) & 1u) != 0u;
    write(light, int2(other), packLight(select(takes, low, float3(1.0))));
    write(width, int2(other), 0u);
}

// A tile, and where it matters the lamps that it is listed for: 14, 14 and 3 bits.
void list(uint which, uint2 tile, uint lamps = 0u) {
    uint o;
    InterlockedAdd(g.tiles[4u * which], 1u, o);
    g.tiles[tileList(which) + o] = tile.x | tile.y << 14 | lamps << 28;
}
uint2 tileAt(uint which, uint group, out uint lamps) {
    const uint t = g.tiles[tileList(which) + group];
    lamps = t >> 28;
    return uint2(t & 0x3fffu, t >> 14 & 0x3fffu);
}
uint2 tileAt(uint which, uint group) {
    uint lamps;
    return tileAt(which, group, lamps);
}

// 256 first rays about a tile say which lamps it needs more of.
[shader("compute")]
[numthreads(8, 8, 1)]
void csNeed(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= tilesOf())) return;
    const int2 b = int2(id.xy) * 2, last = int2(blocks()) - 1;
    uint3 low = kNone, high = 0u;
    for (int y = -1; y <= 2; ++y)
        for (int x = -1; x <= 2; ++x) {
            const uint w = read(seen, clamp(b + int2(x, y), 0, last));
            const uint3 v = uint3(w & 1023u, w >> 10 & 1023u, w >> 20);
            low = min(low, v), high = max(high, select(v == kNone, uint3(0u), v));
        }
    // Two shares a thousandth apart are one that was rounded two ways.
    const bool3 needs = low != kNone && (high == kDiffer || high > low + 2u);
    if (any(needs)) list(kNeed, id.xy, (needs.x ? 1u : 0u) | (needs.y ? 2u : 0u) | (needs.z ? 4u : 0u));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csRest(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    if (!inList(group.x, kNeed)) return;
    uint lamps;
    const uint2 tile = tileAt(kNeed, group.x, lamps), id = tile * 8u + lane.xy;
    ShadowFrame* f = g.frame;
    float3 low = 1.0, high = 0.0, widths = 0.0, met = 0.0;
    if (all(id < size())) {
        const int2 p = int2(id);
        const Pixel x = pixelAt(p);
        const uint share = shareOf(id), first = firstOf(share, f->rays);
        const bool late = f->board != 0u && x.count == 1u && skipped(id);
        for (uint k = 0; k < x.count; ++k) {
            const Surface s = surfaceIn(x, p, k);
            if (!s.lit) continue;
            const Spot spot = spotOf(f, id, s);
            float3 light0 = lightOf(ownLight(p, s.index));
            float3 width0 = widthOf(k == 0u ? read(width, p) : roomFor(s.index) ? g.spare[2u * s.index + 1u] : 0u);
            float3 light = 1.0, width = 0.0;
            for (uint j = 0; j < f->lamps; ++j) {
                if (!everFaces(f, j, spot)) continue;
                if ((lamps >> j & 1u) == 0u) {
                    light[j] = light0[j];
                    continue;
                }
                if (late) {
                    Asked one = {};
                    ask(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, share * f->rays + first), one);
                    light0[j] = one.sent > 0.0 ? one.arrived / one.sent : 1.0, width0[j] = one.width;
                }
                Asked o = {};
                {   // the first ray, as csFirst found it
                    const CastPoint a = pointFor(f, j, spot, share * f->rays + first);
                    const Spot then = spotThen(f, spot, momentOf(a));
                    float far, weight;
                    towards(lampAt(f, j, a), then.at + then.across * a.pixel.x + then.down * a.pixel.y, a.lamp, then.normal, far, weight);
                    if (weight > 0.0) o.arrived = weight * light0[j], o.sent = weight, o.width = width0[j], o.met = width0[j] > 0.0 ? 1.0 : 0.0;
                }
#ifdef GLASS
                if (f->apart != 0u) {
                    // What the glass lets by changes little over a lamp: the first ray's stands for all, and neighbours
                    // share theirs as they share the rest.
                    Asked by = {};
                    if (light0[j] > 0.0) by.arrived = light0[j], by.sent = 1.0;
                    else ask<Asks::Glass>(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, share * f->rays + first), by);
                    o.arrived = light0[j] > 0.0 ? o.sent : 0.0;
                    for (uint t = 1; t < f->rays; ++t) ask<Asks::Opaque>(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, share * f->rays + (t ^ first)), o);
                    if (by.sent > 0.0) o.arrived *= by.arrived / by.sent;
                } else
#endif
                for (uint t = 1; t < f->rays; ++t) ask(g.scene, g.glass, f, j, spot, pointFor(f, j, spot, share * f->rays + (t ^ first)), o);
                if (o.sent > 0.0) light[j] = o.arrived / o.sent;
                if (o.met > 0.0) width[j] = o.width / o.met;
            }
            keepLight(p, s.index, packLight(light));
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
Plane planeOf(uint2 p, uint2 key, out float2 side) {
    const SurfaceCamera c = g.frame->camera;
    const float2 px = float2(p) + .5;
    Plane m;
    m.flat = fromOctahedral(key.y, 14);
    m.ahead = dot(c.ahead, m.flat), m.x = dot(c.across, m.flat), m.y = dot(c.down, m.flat);
    m.at = along(m, px, asfloat(key.x));
    float3 across, down;
    sides(c, sight(c, px), asfloat(key.x), m.flat, across, down);
    side = float2(length(across), length(down));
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

static const float kFull = .8;     // of the filter's window along a line pair: under it a surface asks for itself
static const float kWhole = .7;
static const uint kSliver = 1u << 7;
static const uint kCalm = 16u;     // rays that all agree are enough to ask no more

[shader("compute")]
[numthreads(8, 8, 1)]
void csAlone(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    if (!inList(group.x, kEdge)) return;
    const uint2 id = tileAt(kEdge, group.x) * 8u + lane.xy;
    if (any(id >= size())) return;
    const int2 p = int2(id);
    const float3 width = widthNear(p);
    if (!any(width > 0.0)) return;
    const Pixel x = pixelAt(p);
    for (uint k = 0; k < x.count; ++k) {
        float2 side;
        const Plane m = planeOf(id, keyIn(x, k), side);
        float3 low = lightOf(keptLight(p, indexIn(x, k))), high = low, cover = 1.0, part[2];
        uint many = 1u;
        [ForceUnroll] for (uint axis = 0; axis < 2; ++axis) {
            const int2 way = axis == 0u ? int2(1, 0) : int2(0, 1);
            Reach r = reachOf(width, side[axis]);
            r.nine = 0.0;
            float3 all = 2.0;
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
        bool3 asks = cover < kFull && width > 0.0;
        if (many * g.frame->rays >= kCalm) asks = asks && high - low > 2e-3;
        if (!any(asks)) continue;
        // A floor seen flat has its neighbours along its rows, a leg along its columns: it goes on sharing that way.
        const bool row = all(part[0] >= .9 || !asks), column = all(part[1] >= .9 || !asks);
        // Beside an edge that is a pixel or two wide some neighbour is lit whole and some not at all. Where none is, light falls
        // through a slit, or by a wire, that hides or leaves only some of the lamp: a few rays then tell a tenth of the light
        // from a fifth by chance, in dots that crawl along the beam.
        const bool3 sliver = asks && (high < kWhole || low > 1.0 - kWhole) && width < 3.0 * max(side.x, side.y);
        uint o;
        InterlockedAdd(g.own[kOwnCount], 1u, o);
        if (o >= g.frame->list) continue;
        if ((o & 63u) == 0u) InterlockedAdd(g.own[0], 1u);
        g.own[kOwnHead + 2u * o] = id.x | id.y << 16;
        g.own[kOwnHead + 2u * o + 1u] = k | (asks.x ? 4u : 0u) | (asks.y ? 8u : 0u) | (asks.z ? 16u : 0u) | (row ? 1u : column ? 2u : 3u) << 5 | (any(sliver) ? kSliver : 0u);
    }
}

// Those that share on hold four sets of points between them, the others all the same one: others would leave a pattern.
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwn(uint3 id : SV_DispatchThreadID) {
    ShadowFrame* f = g.frame;
    id.x += 64u * g.seen.x;
    if (id.x >= min(g.own[kOwnCount], f->list)) return;
    const uint at = g.own[kOwnHead + 2u * id.x], what = g.own[kOwnHead + 2u * id.x + 1u];
    const uint2 px = uint2(at & 0xffffu, at >> 16);
    const int2 p = int2(px);
    const uint goes = what >> 5 & 3u, asks = (what & kSliver) != 0u ? min(4u * f->own, 64u) : f->own, set = goes == 1u ? px.x & 3u : goes == 2u ? px.y & 3u : 0u;
    const Surface s = surfaceIn(pixelAt(p), p, what & 3u);
    if (!s.lit) return;
    const Spot spot = spotOf(f, px, s);
    float3 light = lightOf(ownLight(p, s.index));
    for (uint j = 0; j < f->lamps; ++j) {
        if ((what >> (2u + j) & 1u) == 0u || !everFaces(f, j, spot)) continue;
        Asked o = {};
        const uint table = f->lamp[j].kind == kCastSun ? 0u : 1u;
#ifdef GLASS
        if (f->apart != 0u) {
            Asked by = {};
            for (uint t = 0; t < asks; ++t) ask<Asks::Opaque>(g.scene, g.glass, f, j, spot, f->point[table][(16u * set + t) & (64u * f->rays - 1u)], o);
            for (uint t = 0; t < f->apart; ++t) ask<Asks::Glass>(g.scene, g.glass, f, j, spot, f->point[table][(16u * set + t) & (64u * f->rays - 1u)], by);
            if (by.sent > 0.0) o.arrived *= by.arrived / by.sent;
        } else
#endif
        for (uint t = 0; t < asks; ++t) ask(g.scene, g.glass, f, j, spot, f->point[table][(16u * set + t) & (64u * f->rays - 1u)], o);
        light[j] = o.sent > 0.0 ? o.arrived / o.sent : 1.0;
    }
    if (g.spare == nullptr) return keepLight(p, s.index, packLight(light));  // a second view's (from_first.slang)
    keepLight(p, s.index, packLight(light, goes));
    const uint asked = what >> 2 & 7u;
    if (s.index == kFirstSurface) write(width, p, asked);
    else if (roomFor(s.index)) g.spare[2u * s.index + 1u] = asked;
}
// The lamps that a surface goes on to share along this way: where one lamp's edge is narrow and another's is wide, it asks
// the first for itself, and the other's few rays are nothing without the neighbours'.
bool3 shares<let down : bool>(int2 p, uint index, uint goes) {
    if (goes == 0u || goes == (down ? 2u : 1u)) return true;
    const uint asked = index == kFirstSurface ? read(width, p) : roomFor(index) ? g.spare[2u * index + 1u] : 7u;
    return bool3((asked & 1u) == 0u, (asked & 2u) == 0u, (asked & 4u) == 0u);
}

void gather<let down : bool>(uint group, uint2 lane) {
    if (!inList(group, down ? kEdge : kNear)) return;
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
            const Plane m = planeOf(id, keyIn(x, k), side);
            const Reach r = reachOf(width, down ? side.y : side.x);
            const int far = any(r.nine > 0.0) ? 4 : any(r.five > 0.0) ? 2 : 1;
            float3 sum = lightOf(kept) * 2.0, all = 2.0;
            for (int t = -far; t <= far; ++t) {
                const int2 q = p + way * t;
                if (t == 0 || any(q < 0) || any(q >= int2(size()))) continue;
                uint near;
                float w;
                if (!matching(m, q, near, w)) continue;
                const float3 f = w * weightAt(r, abs(t));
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
