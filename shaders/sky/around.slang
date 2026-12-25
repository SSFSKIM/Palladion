//! targets spirv
// How much of the light from all round arrives at each surface of each pixel, by rays over the half sphere that neighbours
// share (cpp/render/sky/sky.h says what goes in and comes out; perf/tools/shadows has the study and its numbers).
//
// A surface asks a few directions, by the cosine about its normal, its neighbours in a block of 4 x 4 the others, and a
// small filter along the surface puts them together; how far it reaches follows from how near the things in the way are.
// The directions repeat every 8 pixels and are the same in every frame, so nothing here reads another frame and nothing
// boils. Kernels come in the order below; `Ask` says whose rays they are.
//
//   key views (Ask::All)    every surface asks
//   see-through ones (Ask::Front) a node of its own, over every second of a key view's pixels each way, of the nearest
//                           see-through surfaces of a view, which no key view shows: all of them ask
//   a frame (Ask::Fresh)    csKnots, csFill, csMissing and csUneven: what the key views before and after it hold, each at the place on its thing where a surface
//                           is, whether that moves or not; and the tiles where a surface finds nothing, or where what moves near
//                           it takes light from it unevenly between the two, which then asks for itself
//
// after each of which come csAsk, csEdges, csAlone, csOwn, csAcross, csDown and csSettle.
//
// While a frame is worked on its product says of a surface that waits for rays kWaits overhead, and of any other
// what it has, which stands beside the rays of its neighbours in the filter as it is. A surface that no light falls on
// is kNoLight, and no neighbour takes from it.
#include "../view3d/surfaces.slang"
#include "../view3d/copied.slang"
#include "parts.slang"
#include "../rays/let_by.slang"

typedef DescriptorHandle<RaytracingAccelerationStructure> CastScene;

struct SkyPoint {
    float3 way;     // about a normal along z
    float x, y;     // where in the pixel the ray leaves, from its middle
    float weight;   // of what it finds in Opens' sums, over the half sphere: any 64 of them that begin at a multiple of 64 give
                    // an open one's exactly
    float pad0, pad1;
};
struct KeyPlace {
    SurfaceCamera camera;
    float3 from;      // the camera's origin, in the frame's space
    float pad;
    float4 ahead;     // xyz: a way's depth
    float4 x, y;      // a point's pixel: dot(way, xyz) / depth, or dot(way, xyz) where nothing is in perspective
};
struct MoverBox {
    float4 row[3];    // the frame's space to the thing's own axes, of length 1, its box's middle at 0
    float3 half;
    uint there;       // 0: it isn't, at that time; 2: nobody can say how much it hides, and each place asks for itself; 3: it
                      // is of several that go each its own way, and places that they hide much from ask
};
struct MoverWay {     // of the same thing: its box's middles in the frame and in the key views, and
    float3 middle0;
    float size;       // half of its diagonal, the most of the three
    float3 middle1;
    float turns;      // the furthest that a corner goes from one of the three to another, seen from the middle
    float3 middle2;
    uint known;       // 0: some box says it isn't there or cannot be told
};
struct Carried {      // a draw in a key view
    float4 row[3];    // take a point of it to where it is there, in the frame's space
    uint there;       // 0: its light is not in that view; 2: its copies have other places there, by the CopiedThere of number
    uint copied;      // this, which come after From
    uint pad0, pad1;
};
struct CopiedThere {  // where a draw's copies stand in a key view
    uint* which;      // which child each row shows, and where it stands: three rows of four (rows.h)
    float* matrices;
    float4 space[3];  // from what those lead to, to the frame's space; and from the mesh's own space to the copied child's
    float4 below[3];
    uint child, rows, pad0, pad1;
};
static const uint kPoints = 256u;
static const uint kMostBoxes = 1024u;
static const uint kParts = 4u;  // the product is what an open surface's light is to be multiplied by, not that light
static const uint kLoose = 16u;  // things move among copies, and nobody knows how far these reach
static const uint kFront = 8u;  // the nearest see-through surfaces, which are in no key view; `now` holds what arrives at them
static const float4 kWaits = float4(-1, 0, 0, 0), kNoLight = float4(0, 0, 0, -1);

// A node's values, in stream memory; sky.h's Frame. After it, by `draws` and `through`, two tables: view3d::chunk_draws,
// and view3d::Takes (rays/let_by.slang), where some caster is translucent or has holes.
struct SkyFrame {
    SurfaceCamera camera;
    uint rays;        // of a surface, shared with neighbours: 4
    uint own;         // of a surface that asks for itself
    uint mask;        // the shutter's moments that the view shows
    uint room;        // records of the pixels' other surfaces
    uint list;        // surfaces that may ask for themselves
    uint keys;        // key views: 0 to 2
    uint boxes;       // things that move between the key views
    uint draws;       // where that table begins, in words from the end of this
    float reach;      // metres: what stands further off takes nothing of a fill
    float weight;     // of the second key view
    uint through;     // as `draws`; 0: nothing is translucent
    uint flags;       // kParts, kFront, kLoose
    uint by;          // the view's surfaces are those of every `by`th pixel each way
    uint carry;       // as `draws`: three rows a draw, which take a point of its to where it was in the view that `now` is of;
                      // 0: nothing has moved since
    uint apart;       // csKnots looks light up at every so many pixels each way: 2 or 4
    uint then;        // as `draws`: a Carried a draw, for each key view one after another
    uint box;         // as `draws`: a MoverWay for each of `boxes`; then a MoverBox for each as it stands in the frame, then
                      // so in its key views
    uint pad0, pad1, pad2;
    KeyPlace key[2];
    KeyPlace now;     // the view that holds what arrives at see-through surfaces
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

// What a frame takes from.
struct From {
    uint2 keyK[2];     // a key view's product: its surfaces' k and light; and their places in `rest` by pixel, then those,
    uint2 keyLight[2]; // k, light and Opens together
    uint2 keyA[2], keyB[2];
    uint* keyRest[2];
    uint2 nowK;        // the surfaces that `now` is of, each `nowBy`th pixel's: k, `more` and `rest`; and what it holds of them
    uint2 nowMore;
    uint2 nowLight, nowA, nowB;
    uint4* nowOthers;
    uint4* nowRest;
    uint nowRoom;      // records of the last
    uint nowBy;
    uint keyRoom[2];   // and of the key views' other surfaces
    uint2 linear;      // a sampler, between texels and held at the edge
    uint* copies;      // the product of engine.copies, where copies have moved since the view that `now` is of
    CopiedPlaces places;  // `then`: that view's
    uint draws, pad;   // how many there are: the word of every copy's chunk (surfaces.slang, drawIn)
};
struct Push {
    SkyFrame* frame;
    uint* lists;    // kHead words, then three lists of tiles
    uint* own;      // kOwnHead words, then the surfaces that ask for themselves, two words each
    uint4* work;    // Found by pixel and then by Surface::index; as much again between the filter's two passes; and as much as
                    // that for their Opens. csKnots says what a frame's first three have in it
    uint* edge;     // to the *Own*, which band they are; else by 4 x 4: how far off what is in the way stands, metres, two halves: for the sky, for a fill. Less than
                    // 0 where the rays agree; 0 where nothing is in the way
    uint4* others;  // Surfaces::rest
    uint4* rest;    // the product's
    DescriptorHandle<Texture2D<uint2>> k;  // and these three with `others`, the view's Surfaces
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    uint2 light;    // the product's first surfaces: Round's three
    uint2 openA, openB;
#ifdef TAKE
    uint64_t from;  // From
    uint* doubts;   // csUneven's arguments, and how many it is to ask about
#elif defined(KEEP)
    uint2 keptK;
    uint* keptRest;
#else
    CastScene scene;   // all that casts
#endif
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float4 lightAt(int2 p) { return DescriptorHandle<Texture2D<float4>>(g.light).Load(int3(p, 0)); }
float4 lightBack(int2 p) { return DescriptorHandle<RWTexture2D<float4>>(g.light).Load(p); }  // where the pass writes it too
void setLight(int2 p, float4 v) { DescriptorHandle<RWTexture2D<float4>>(g.light).Store(p, v); }
void setOpens(int2 p, Opens v) {
    DescriptorHandle<RWTexture2D<float4>>(g.openA).Store(p, v.a);
    DescriptorHandle<RWTexture2D<float4>>(g.openB).Store(p, v.b);
}
Opens opensAt(uint2 a, uint2 b, int2 p) {
    Opens o = { DescriptorHandle<Texture2D<float4>>(a).Load(int3(p, 0)), DescriptorHandle<Texture2D<float4>>(b).Load(int3(p, 0)) };
    return o;
}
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
float4 productAt(int2 p, uint index) { return index == kFirstSurface ? lightAt(p) : roomFor(index) ? aroundOf(g.rest[index].xy) : 0.0; }
Opens productOpens(int2 p, uint index) { return index == kFirstSurface ? opensAt(g.openA, g.openB, p) : opensOf(g.rest[index].zw); }
void setProduct(int2 p, uint index, float4 v, Opens opens) {
    if (index == kFirstSurface) setLight(p, v), setOpens(p, opens);
    else if (roomFor(index)) g.rest[index] = uint4(packAround(v), packOpens(opens));
}
uint drawOf(Surface s) { return drawIn(after(g.frame) + g.frame->draws, s.triangle); }

// A ray begins as far off its surface as the greater of eight of the last bits that its place is told in and a tenth of a
// pixel, as the lamps' do (shadows/trace.slang), or it would meet the triangle it leaves.
static const float kBits = 8.0 / 8388608.0, kAside = .1;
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
float3 sight(SurfaceCamera c, float2 px) { return c.perspective != 0.0 ? c.ahead + c.across * px.x + c.down * px.y : c.ahead; }
// At grazing angles the pixel's strip on the surface has no end: 1 / .06 of the pixel is the longest.
void sides(SurfaceCamera c, float3 way, float depth, float3 flat, out float3 across, out float3 down) {
    const float scale = c.perspective != 0.0 ? depth : 1.0;
    const float into = 1.0 / min(dot(way, flat), -.06 * length(way));
    across = c.across * scale, down = c.down * scale;
    across -= way * (dot(across, flat) * into);
    down -= way * (dot(down, flat) * into);
}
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
    o.off = max(kBits * max(max(large.x, large.y), max(large.z, s.depth)), kAside * sqrt(min(dot(o.across, o.across), dot(o.down, o.down))));
    o.lift = lifted(way, s.flat, o.off);
    return o;
}

// A surface's plane, and a pixel's two sides on it: all that a neighbour must agree with.
struct Plane {
    float3 flat;
    float ahead, x, y;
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
    m.tolerance = 1.0 / (side.x * 1.5 + kBits * asfloat(key.x));
    return m;
}
// ---- what moves between the key views -----------------------------------------------------------------------------------

// A side of a polygon's sum by Lambert, from the ways to its two ends, over 2 pi (the fit of Heitz, Dupuy, Hill and Neubelt 2016).
float3 sideOf(float3 u, float3 v) {
    const float x = dot(u, v), y = abs(x);
    const float t = (.8543985 + (.4965155 + .0145206 * y) * y) / (3.4175940 + (4.1616724 + y) * y);
    return cross(u, v) * (x > 0.0 ? t : .5 * rsqrt(max(1.0 - x * x, 1e-7)) - t);
}
// How much of what falls evenly on a place is behind a thing that moves, as its box stands at one of three times: the sum over
// the sides that look this way, and what of it is under the horizon as of a round thing of that size. And what it takes of a
// fill, which hangs on how far off it is: each side as far as in the middle of its sum's ways.
static const float kSmall = .004;  // of its distance's square its half axes' are less: it hides less than a four hundredth
MoverWay* waysOf() { return (MoverWay*)(after(g.frame) + g.frame->box); }
MoverBox* boxesAt(uint time) { return (MoverBox*)(waysOf() + g.frame->boxes) + time * g.frame->boxes; }
// `far`: at all three times so far off that one way and one distance stand for all of the box. `within`: the place is in the
// box, which says nothing then.
float2 hides(MoverBox b, bool far, float3 at, float3 normal, inout bool within) {
    const float3 q = float3(dot(b.row[0], float4(at, 1)), dot(b.row[1], float4(at, 1)), dot(b.row[2], float4(at, 1)));
    if (b.there == 0u) return 0.0;
    if (all(abs(q) <= b.half)) {
        within = true;
        return 0.0;
    }
    const float3 n = float3(dot(b.row[0].xyz, normal), dot(b.row[1].xyz, normal), dot(b.row[2].xyz, normal));
    if (dot(abs(n), b.half) <= dot(n, q)) return 0.0;
    const float reach = g.frame->reach, d2 = dot(q, q);
    if (far) {
        const float3 e = abs(q);
        const float off = sqrt(d2), much = 4.0 * (b.half.y * b.half.z * e.x + b.half.x * b.half.z * e.y + b.half.x * b.half.y * e.z) / (3.14159265 * d2 * off);
        const float up = -dot(q, n) / off, rise = dot(abs(n), b.half) / off;
        const float over = up >= rise ? up : (up + rise) * (up + rise) / (4.0 * max(rise, 1e-6));
        return much * over * float2(1.0, (1.0 - .5 * off / reach) * saturate((1.2 * reach - off) / (.4 * reach)));
    }
    float3 sum = 0.0;
    float all = 1e-20, near = 0.0;
    [ForceUnroll] for (uint a = 0; a < 3; ++a) {
        if (abs(q[a]) <= b.half[a]) continue;
        const uint i = (a + 1u) % 3u, j = (a + 2u) % 3u;
        float3 v[4];
        [ForceUnroll] for (uint c = 0; c < 4; ++c) {
            float3 to = -q;
            to[a] += q[a] > 0.0 ? b.half[a] : -b.half[a];
            to[i] += c == 1u || c == 2u ? b.half[i] : -b.half[i];
            to[j] += c >= 2u ? b.half[j] : -b.half[j];
            v[c] = to * rsqrt(max(dot(to, to), 1e-20));
        }
        const float3 one = sideOf(v[0], v[1]) + sideOf(v[1], v[2]) + sideOf(v[2], v[3]) + sideOf(v[3], v[0]);
        const float much = length(one), off = (abs(q[a]) - b.half[a]) * much / max(abs(one[a]), 1e-20);
        sum += q[a] > 0.0 ? -one : one;
        all += much, near += much * (1.0 - .5 * off / reach) * saturate((1.2 * reach - off) / (.4 * reach));
    }
    const float l = length(sum);
    return saturate((l * l + dot(sum, n)) / (l + 1.0)) * float2(1.0, near / all);
}
static const float kUneven = .012;  // off the line between the two key views by so much of the half sphere, a place asks for itself
static const float kFar = .05;      // and where the boxes say nothing, where the two views differ by so much

groupshared uint groupSome, groupRest, groupFirst;
void clearEdges(uint2 group, uint at) {
    if (at >= 4u) return;
    const uint2 b = group * 2u + uint2(at & 1u, at >> 1);
    if (all(b < blocks())) setEdge(b, 0.0);
}

#if !defined(TAKE) && !defined(KEEP)
[shader("compute")]
[numthreads(8, 8, 1)]
void csNear(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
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
            some |= s.lit;
            setProduct(p, s.index, s.lit ? kWaits : kNoLight, (Opens)0);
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
FromKey fromKey(uint j, Spot s, float tolerance) {
    From* of = (From*)g.from;
    const KeyPlace v = g.frame->key[j];
    FromKey o = {};
    const Corners all = cornersOf(v, s.at, s.flat);
    if (!all.some) return o;
    DescriptorHandle<Texture2D<uint2>> ks = DescriptorHandle<Texture2D<uint2>>(of->keyK[j]);
    DescriptorHandle<Texture2D<float4>> lights = DescriptorHandle<Texture2D<float4>>(of->keyLight[j]);
    // Its four are pixels of one flat thing nearly everywhere: then what they hold is one filtered read.
    uint2 keys[4];
    bool one = true;
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const int2 at = all.first + int2(c & 1u, c >> 1);
        keys[c] = ks.Load(int3(clamp(at, 0, all.wide - 1), 0));
        const Corner q = cornerOf(v, all, c, s.flat);
        one = one && keys[c].y == keys[0].y && (q.share == 0.0 || abs(q.into * asfloat(keys[c].x) + q.from - all.plane) * tolerance < .8);
    }
    if (one && keys[0].y >> 28 != 0u && dot(fromOctahedral(keys[0].y, 14), s.flat) > .9) {
        const DescriptorHandle<SamplerState> linear = DescriptorHandle<SamplerState>(of->linear);
        const float2 at = (float2(all.first) + all.part + .5) / float2(all.wide);
        o.light = lights.SampleLevel(linear, at, 0.0), o.found = 1.0;
        o.opens.a = DescriptorHandle<Texture2D<float4>>(of->keyA[j]).SampleLevel(linear, at, 0.0), o.opens.b = DescriptorHandle<Texture2D<float4>>(of->keyB[j]).SampleLevel(linear, at, 0.0);
        return o;
    }
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const Corner q = cornerOf(v, all, c, s.flat);
        if (q.share == 0.0) continue;
        const uint2 key = keys[c];
        const uint n = key.y >> 28;
        if (n == 0u) continue;
        float w = isIt(q, all, key, s.flat, tolerance);
        if (w > 0.0) {
            const float4 light = lights.Load(int3(q.at, 0));
            if (light.w >= 0.0) o.light += light * (q.share * w), o.found += q.share * w, o.opens = plus(o.opens, opensAt(of->keyA[j], of->keyB[j], q.at), q.share * w);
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
// The same of `now`: what arrives at a see-through surface, as kParts has it.
void add(inout FromKey o, float4 light, Opens opens, float share) {
    if (light.w >= 0.0) o.light += light * share, o.found += share, o.opens = plus(o.opens, opens, share);
}
FromKey fromNow(float3 at, float3 flat, float tolerance) {
    From* of = (From*)g.from;
    const KeyPlace v = g.frame->now;
    FromKey o = {};
    const Corners all = cornersOf(v, at, flat);
    if (!all.some) return o;
    DescriptorHandle<Texture2D<uint2>> ks = DescriptorHandle<Texture2D<uint2>>(of->nowK);
    DescriptorHandle<Texture2D<uint>> mores = DescriptorHandle<Texture2D<uint>>(of->nowMore);
    DescriptorHandle<Texture2D<float4>> lights = DescriptorHandle<Texture2D<float4>>(of->nowLight);
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const Corner q = cornerOf(v, all, c, flat);
        if (q.share == 0.0) continue;
        const int3 there = int3(q.at * int(of->nowBy), 0);
        const uint2 key = ks.Load(there);
        const uint n = key.y >> 28;
        if (n == 0u) continue;
        float w = isIt(q, all, key, flat, tolerance);
        if (w > 0.0) {
            add(o, lights.Load(int3(q.at, 0)), opensAt(of->nowA, of->nowB, q.at), q.share * w);
            continue;
        }
        if (n == 1u) continue;
        const uint more = mores.Load(there);
        for (uint l = 0; l + 1u < n; ++l) {
            if (more + l >= of->nowRoom) break;
            w = isIt(q, all, of->nowOthers[more + l].xy, flat, tolerance);
            if (w <= 0.0) continue;
            add(o, aroundOf(of->nowRest[more + l].xy), opensOf(of->nowRest[more + l].zw), q.share * w);
            break;
        }
    }
    return o;
}
// A normal by a matrix: by two ways across it, which any matrix takes with it. One that is mirrored on the way has its other side out.
float3 turned(float3x3 turn, float3 normal) {
    const float3 a = normalize(abs(normal.z) < .7 ? cross(normal, float3(0, 0, 1)) : cross(normal, float3(1, 0, 0))), b = cross(normal, a);
    const float3 n = cross(mul(turn, a), mul(turn, b));
    return dot(n, n) > 0.0 ? normalize(determinant(turn) < 0.0 ? -n : n) : normal;
}
void carry(float4 row[3], inout float3 at, inout float3 flat, inout float3 normal) {
    const float3x3 turn = float3x3(row[0].xyz, row[1].xyz, row[2].xyz);
    at = mul(turn, at) + float3(row[0].w, row[1].w, row[2].w);
    flat = turned(turn, flat), normal = turned(turn, normal);
}
// A see-through surface goes to where it was in the view that `now` is of.
void carried(uint draw, uint triangle, inout float3 at, inout float3 flat) {
    if (g.frame->carry == 0u) return;
    From* of = (From*)g.from;
    float4 row[3];
    if (draw < of->draws) {
        float4* its = (float4*)(after(g.frame) + g.frame->carry) + 3u * draw;
        row[0] = its[0], row[1] = its[1], row[2] = its[2];
    } else if (of->copies == nullptr || !copyCarried(of->copies, &of->places, copyOf(of->copies, &of->places, triangle), of->places.then[0], row)) {
        return;
    }
    float3 normal = flat;
    carry(row, at, flat, normal);
}
// The copy of one of the draws, from where it is in the frame to where its row stands in a key view.
bool copyThere(From* of, uint copy, CopiedThere* t, out float4 row[3]) {
    row = {};
    const CopiedPlace a = *copyAt(of->copies, of->places.now, copy);
    const uint number = a.word >> 2;
    if (number >= t->rows || t->which[number] != t->child) return false;
    float4* m = (float4*)(t->matrices + 12u * number);
    float3 b[4];  // its axes and origin there
    [ForceUnroll] for (uint j = 0; j < 4; ++j) {
        const float4 q = float4(t->below[0][j], t->below[1][j], t->below[2][j], j == 3u ? 1.0 : 0.0);
        const float4 r = float4(dot(m[0], q), dot(m[1], q), dot(m[2], q), q.w);
        b[j] = float3(dot(t->space[0], r), dot(t->space[1], r), dot(t->space[2], r));
    }
    const float3 x = float3(a.turn[0], a.turn[1], a.turn[2]), y = float3(a.turn[3], a.turn[4], a.turn[5]), z = float3(a.turn[6], a.turn[7], a.turn[8]);
    const float3 u = cross(y, z), v = cross(z, x), w = cross(x, y);
    const float volume = dot(x, u);
    if (volume == 0.0) return false;
    CopiedPlaces* c = &of->places;
    const float3 from = (float3(a.high[0], a.high[1], a.high[2]) - float3(c->originHigh[0], c->originHigh[1], c->originHigh[2])) +
                        (float3(a.low[0], a.low[1], a.low[2]) - float3(c->originLow[0], c->originLow[1], c->originLow[2]));
    [ForceUnroll] for (uint r = 0; r < 3; ++r) {
        const float3 by = (u * b[0][r] + v * b[1][r] + w * b[2][r]) / volume;
        row[r] = float4(by, b[3][r] - dot(by, from));
    }
    return true;
}
// And any surface to where its thing is in a key view. False: it isn't there, or is of another shape.
bool thereIn(uint key, uint draw, uint triangle, inout Spot s) {
    From* of = (From*)g.from;
    uint copy = 0u;
    if (draw >= of->draws) {
        if (of->copies == nullptr) return false;
        copy = copyOf(of->copies, &of->places, triangle);
        draw = of->copies[of->places.chunks + 7u * (((triangle - 1u) >> of->places.bits) - of->places.first)];
    }
    const Carried c = *((Carried*)(after(g.frame) + g.frame->then) + of->draws * key + draw);
    if (c.there == 0u) return false;
    float4 row[3] = { c.row[0], c.row[1], c.row[2] };
    if (c.there == 2u && !copyThere(of, copy, (CopiedThere*)(of + 1) + c.copied, row)) return false;
    carry(row, s.at, s.flat, s.normal);
    return true;
}

struct Taken {
    float4 light;  // kWaits: nothing has it
    Opens opens;
};
// Where a surface that has its light from key views is, in the frame and in each of them: how much of it is the second's.
struct Stood {
    float3 at[3], flat[3];
    float second;  // below 0: it has none from there
    float apart;   // how much the light differs from the one to the other
    uint draw;
};
// What of the sky a surface got while it faced elsewhere, as it faces now: by the parts of the sky's three that got through.
float3 refaced(float3 light, float then, float now) {
    if (abs(then - now) < 1e-3) return light;
    const float3 all = openSky(then), to = openSky(now);
    const float through = saturate((light.x + light.y + light.z) / max(all.x + all.y + all.z, 1e-6));
    return to * lerp(float3(through), saturate(light / max(all, 1e-6)), saturate(all * 20.0));
}
Taken takenAt(uint2 id, Surface s, out Stood stood) {
    SkyFrame* f = g.frame;
    stood = (Stood)0, stood.second = -1.0;
    Taken o = { kNoLight, (Opens)0 };
    if (!s.lit) return o;
    const Spot spot = spotOf(id, s);
    const uint draw = drawOf(s);
    if ((f->flags & kFront) != 0u) {
        float3 at = spot.at, flat = spot.flat;
        carried(draw, s.triangle, at, flat);
        const FromKey now = fromNow(at, flat, 1.0 / (length(spot.across) * 1.5 * float(((From*)g.from)->nowBy) + spot.off));
        o.light = kWaits;
        if (now.found > .2) o.light = now.light / now.found * float4(openSky(s.normal.z), 1.0), o.opens = times(now.opens, 1.0 / now.found);
        return o;
    }
    FromKey from[2] = { (FromKey)0, (FromKey)0 };
    Spot there[2] = { spot, spot };
    if (f->keys != 0u) {
        const float larger = max(float(f->camera.width) / float(f->key[0].camera.width), 1.0);
        const float tolerance = 1.0 / (length(spot.across) * 1.5 * larger + spot.off);
        for (uint k = 0; k < f->keys; ++k)
            if (thereIn(k, draw, s.triangle, there[k])) {
                FromKey o = fromKey(k, there[k], tolerance);
                if (o.found > 0.0) o.light.xyz = refaced(o.light.xyz / o.found, there[k].normal.z, spot.normal.z) * o.found;
                from[k] = o;
            }
    }
    const FromKey a = from[0], b = from[1];
    const bool first = a.found > .2, second = b.found > .2;
    o.light = kWaits;
    if (!first && !second) return o;
    const float ca = first ? saturate((a.found - .2) * 4.0 + .001) * (1.0 - f->weight) : 0.0, cb = second ? saturate((b.found - .2) * 4.0 + .001) * f->weight : 0.0;
    const float t = !second ? 0.0 : !first ? 1.0 : cb / (ca + cb);
    // Among copies, and inside a thing's box, a place says itself that something came near it or went: by what it got before and after.
    const float4 other = t > 0.0 && t < 1.0 ? abs(a.light / a.found - b.light / b.found) : 0.0;
    stood.apart = max(max(other.x, other.y), max(other.z, other.w));
    if ((f->flags & kLoose) != 0u && stood.apart > kFar) return o;
    const float u = (1.0 - t) / max(a.found, 1e-6), v = t / max(b.found, 1e-6);
    o.light = a.light * u + b.light * v, o.opens = plus(times(a.opens, u), b.opens, v);
    stood.at[0] = spot.at, stood.flat[0] = spot.flat, stood.second = t, stood.draw = draw;
    [ForceUnroll] for (uint k = 0; k < 2; ++k) stood.at[k + 1u] = there[k].at, stood.flat[k + 1u] = there[k].flat;
    return o;
}

// Between its key views a place's light goes evenly from the one to the other, unless what moves passes it in between, or
// comes and goes there; or it is on what moves, and passes something itself. That is told by how much their boxes, and those of
// what holds still beside them, hide from it at the three times.

// How near to a thing: places within `about` of `at` at one of the three times, of a thing with its middle `off` there. By its
// box where it is long for how near it is.
float nearTo(uint b, uint time, float size, float off, float3 at, float about) {
    if (off > 2.0 * size) return off - .7 * size;
    const MoverBox x = boxesAt(time)[b];
    const float3 q = float3(dot(x.row[0], float4(at, 1)), dot(x.row[1], float4(at, 1)), dot(x.row[2], float4(at, 1)));
    return max(length(max(abs(q) - x.half, 0.0)) - about, 0.0);
}
// How far what a thing hides leaves that line, for places so near it, by how far it goes from the one view to the other as they
// see it, and how far it is off its own even way: what is hidden goes by the square of size over distance, and what is taken
// of a fill by the distance too, within the reach.
float leavesLine(float size, float near, float goes, float off, float second) {
    const float d = max(near, .01 * size), part = min(size * size / (d * d), 1.0), reach = g.frame->reach;
    const float bend = goes / d, aside = off / d, even = second * (1.0 - second), close = saturate(2.0 - d / reach);
    return part * min(even * bend * (3.0 * bend + 2.0 * close * d / reach) + 2.0 * aside, 1.0);
}
static const float kLittle = .002;  // no more than this of one thing is nothing
static const uint kSeveral = 24u;   // places near more things than so many ask without a closer look, if what these could do adds up

// Of all the things a group of 64 places first finds those that can matter to any of them.
groupshared float3 groupAt[5][64], groupFrom[5], groupTo[5];  // where the places are at the three times; how far they go from the one key view to the
                                                              // other; and how far off that way they are in the frame
groupshared bool groupHas[64], groupAny, groupAlone;  // the last: one key view alone shows some of them
groupshared uint groupNear[kMostBoxes / 32u];
void findNear(uint lane, Stood s) {
    const uint n = g.frame->boxes;
    groupHas[lane] = n != 0u && s.second >= 0.0;
    [ForceUnroll] for (uint k = 0; k < 3; ++k) groupAt[k][lane] = s.at[k];
    groupAt[3][lane] = s.at[2] - s.at[1], groupAt[4][lane] = s.at[0] - lerp(s.at[1], s.at[2], s.second);
    if (lane < kMostBoxes / 32u) groupNear[lane] = 0u;
    if (lane == 0u) groupAny = groupAlone = false;
    GroupMemoryBarrierWithGroupSync();
    if (groupHas[lane]) groupAny = true;
    if (groupHas[lane] && abs(s.second - g.frame->weight) > 1e-3) groupAlone = true;
    if (lane < 5u) {
        float3 low = 1e30, high = -1e30;
        for (uint i = 0; i < 64; ++i)
            if (groupHas[i]) low = min(low, groupAt[lane][i]), high = max(high, groupAt[lane][i]);
        groupFrom[lane] = low, groupTo[lane] = high;
    }
    GroupMemoryBarrierWithGroupSync();
    if (groupAny)
        for (uint b = lane; b < n; b += 64u) {
            const MoverWay w = waysOf()[b];
            bool near = w.known == 0u;
            if (!near) {
                const float3 middle[3] = { w.middle0, w.middle1, w.middle2 };
                float close = 1e30;
                [ForceUnroll] for (uint k = 0; k < 3; ++k) {
                    const float3 off = max(max(groupFrom[k] - middle[k], middle[k] - groupTo[k]), 0.0);
                    close = min(close, nearTo(b, k, w.size, length(off), .5 * (groupFrom[k] + groupTo[k]), .5 * length(groupTo[k] - groupFrom[k])));
                }
                // The most over the places.
                const float3 way = w.middle2 - w.middle1, goes = max(abs(way - groupFrom[3]), abs(way - groupTo[3]));
                const float3 aside = w.middle0 - lerp(w.middle1, w.middle2, g.frame->weight), off = max(abs(aside - groupFrom[4]), abs(aside - groupTo[4]));
                near = leavesLine(w.size, close, length(goes) + w.turns, length(off) + (groupAlone ? length(goes) : 0.0) + w.turns, .5) > kLittle;
            }
            if (near) InterlockedOr(groupNear[b >> 5], 1u << (b & 31u));
        }
    GroupMemoryBarrierWithGroupSync();
}
// Of one place; `far` as `hides` takes it.
float leavesLine(Stood s, uint b, out bool far) {
    const MoverWay w = waysOf()[b];
    far = false;
    if (w.known == 0u) return 1.0;
    const float3 to[3] = { w.middle0 - s.at[0], w.middle1 - s.at[1], w.middle2 - s.at[2] };
    float close = 1e30;
    [ForceUnroll] for (uint k = 0; k < 3; ++k) close = min(close, nearTo(b, k, w.size, length(to[k]), s.at[k], 0.0));
    const float reach = g.frame->reach, off = min(length(to[0]), min(length(to[1]), length(to[2])));
    far = w.size < .25 * off && (w.size < .2 * reach || off - w.size > 1.2 * reach);
    const bool both = s.second > 0.0 && s.second < 1.0;
    return leavesLine(w.size, close, length(to[2] - to[1]) + w.turns, length(to[0] - lerp(to[1], to[2], s.second)) + w.turns * (both ? .25 : 1.0), s.second);
}
// Whether what arrives at a place is off that line, so that it has to ask.
bool uneven(Stood s) {
    if (s.second < 0.0 || !groupAny) return false;
    const uint words = (g.frame->boxes + 31u) / 32u;
    uint many = 0u;
    float most = 0.0;
    bool far;
    for (uint i = 0; i < words; ++i)
        for (uint bits = groupNear[i]; bits != 0u; bits &= bits - 1u) {
            const float much = leavesLine(s, i * 32u + firstbitlow(bits), far);
            if (much <= kLittle) continue;
            ++many, most += much;
            if (many > kSeveral && most > .15) return true;
        }
    if (most <= .5 * kUneven) return false;
    float2 left[3] = { float2(1.0), float2(1.0), float2(1.0) };
    bool within = false;
    for (uint i = 0; i < words; ++i)
        for (uint bits = groupNear[i]; bits != 0u; bits &= bits - 1u) {
            const uint b = i * 32u + firstbitlow(bits);
            if (leavesLine(s, b, far) <= kLittle) continue;
            for (uint k = 0; k < 3; ++k) {
                if (k != 0u && (k == 1u ? s.second == 1.0 : s.second == 0.0)) continue;
                const MoverBox x = boxesAt(k)[b];
                if (x.there == 2u) return true;
                const float2 it = hides(x, far, s.at[k], s.flat[k], within);
                if (x.there == 3u && it.x > 2.0 * kUneven) return true;
                left[k] *= 1.0 - it;
            }
        }
    return (within && s.apart > kFar) || any(abs(left[0] - lerp(left[1], left[2], s.second)) > kUneven);
}

// The light of a surface changes little from a pixel to the next, and a key view has fewer of them than a large picture. So
// csKnots looks it up at every `apart`th pixel each way, and csFill gives a pixel between four that are its own surface what
// they have. One that is not between such, and the surfaces behind a pixel's first, are listed and look for themselves. What
// either finds stands while no mover is near; csUneven comes after each of the two and says where one is.
//   work: two words of 16 bytes a knot, its light and Opens and then its surface's k and what it is; then two lists: of what
//   looks for itself, pixel and surface, 8 bytes each; and of what csUneven is to ask about, Doubt
static const uint kKnot = 1u, kUnevenKnot = 2u;  // what a knot is, or 0: nothing
uint2 knots() { return (size() - 1u) / g.frame->apart + 1u; }
uint2* missing() {
    const uint2 n = knots();
    return (uint2*)(g.work + 2u * n.x * n.y);
}
uint2* doubted() { return missing() + size().x * size().y + g.frame->room; }
// What a group is in doubt about, in one stretch of the list: what csUneven's groups ask about is then near one another, and so
// are the movers near any of it. A pixel; and its surface, four bits, whether it is a knot, and Stood's `second` and `apart`,
// 13 bits each. Knots, which are in doubt together, have one of its groups for each of theirs, with kNoPlace where one isn't.
static const uint kNoPlace = 0xffffffffu;
groupshared uint groupDoubts, groupDoubtsAt;
void doubt<let Knot : bool>(uint lane, bool any, uint2 px, uint surface, Stood s) {
    if (lane == 0u) groupDoubts = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint its = 0u;
    any = any && g.frame->boxes != 0u && s.second >= 0.0;
    if (any) InterlockedAdd(groupDoubts, 1u, its);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u && groupDoubts != 0u) {
        const uint takes = Knot ? 64u : groupDoubts;
        uint o;
        InterlockedAdd(g.doubts[3], takes, o);
        InterlockedMax(g.doubts[0], (o + takes + 63u) / 64u);
        groupDoubtsAt = o;
    }
    GroupMemoryBarrierWithGroupSync();
    if (Knot && groupDoubts != 0u && lane >= groupDoubts) doubted()[groupDoubtsAt + lane] = kNoPlace;
    if (!any) return;
    const uint second = uint(s.second * 8190.0 + .5), apart = uint(saturate(s.apart) * 8191.0 + .5);
    doubted()[groupDoubtsAt + its] = uint2(px.x | px.y << 16, surface | (Knot ? 16u : 0u) | second << 5 | apart << 18);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csKnots(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    const uint2 n = knots(), p = id.xy * g.frame->apart;
    if (all(id.xy == 0u)) g.doubts[1] = g.doubts[2] = 1u;
    Taken t = { kWaits, (Opens)0 };
    Stood stood = (Stood)0;
    if (all(id.xy < n)) {
        const Pixel x = pixelAt(int2(p));
        if (x.count != 0u) {
            const Surface s = surfaceIn(x, int2(p), 0u);
            if (s.lit) t = takenAt(p, s, stood);
        }
        uint4* to = g.work + 2u * (id.y * n.x + id.x);
        to[1] = uint4(x.first, t.light.x < 0.0 ? 0u : kKnot, stood.draw);
        if (t.light.x >= 0.0) to[0] = uint4(packAround(t.light), packOpens(t.opens));
    }
    doubt<true>(lane, t.light.x >= 0.0, p, 0u, stood);
}
// Its tile asks. The first to say so lists it, by a mark in one of its edges, which the asking writes.
void waits(uint2 px, uint index) {
    setProduct(int2(px), index, kWaits, (Opens)0);
    const uint2 tile = px / 8u;
    uint before;
    InterlockedOr(g.edge[tile.y * 2u * blocks().x + tile.x * 2u], 1u, before);
    if (before == 0u) list(kAsk, tile);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csUneven(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    const uint2 what = id.x < g.doubts[3] ? doubted()[id.x] : kNoPlace;
    const bool here = what.x != kNoPlace;
    const uint2 px = uint2(what.x & 0xffffu, what.x >> 16);
    Stood stood = (Stood)0;
    stood.second = -1.0;
    uint index = 0u;
    if (here) {
        const Surface s = surfaceIn(pixelAt(int2(px)), int2(px), what.y & 15u);
        const uint draw = drawOf(s);
        const Spot spot = spotOf(px, s);
        index = s.index;
        stood.at[0] = spot.at, stood.flat[0] = spot.flat;
        for (uint k = 0; k < 2; ++k) {
            Spot there = spot;
            if (k < g.frame->keys) thereIn(k, draw, s.triangle, there);
            stood.at[k + 1u] = there.at, stood.flat[k + 1u] = there.flat;
        }
        const uint second = what.y >> 5 & 0x1fffu;
        stood.second = float(second) / 8190.0, stood.apart = float(what.y >> 18 & 0x1fffu) / 8191.0;
        if (abs(stood.second - g.frame->weight) < 1e-3) stood.second = g.frame->weight;
    }
    findNear(lane, stood);
    if (!here || !uneven(stood)) return;
    if ((what.y & 16u) != 0u) {
        const uint2 k = px / g.frame->apart;
        g.work[2u * (k.y * knots().x + k.x) + 1u].z = kUnevenKnot;
    } else {
        waits(px, index);
    }
}
bool filled(uint2 id, Pixel x, Surface s, out Taken o) {
    o = (Taken)0;
    const uint apart = g.frame->apart;
    const uint2 n = knots(), low = id / apart;
    const float2 part = float2(id - low * apart) / float(apart);
    float2 side;
    const Plane m = planeOf(id, x.first, side);
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const uint2 at = low + uint2(c & 1u, c >> 1);
        const float share = ((c & 1u) != 0u ? part.x : 1.0 - part.x) * ((c >> 1) != 0u ? part.y : 1.0 - part.y);
        if (share == 0.0) continue;
        if (any(at >= n)) return false;
        uint4* knot = g.work + 2u * (at.y * n.x + at.x);
        const uint4 k = knot[1];
        if (k.z != kKnot || abs(along(m, float2(at * apart) + .5, asfloat(k.x)) - m.at) * m.tolerance > 1.0 || dot(fromOctahedral(k.y, 14), m.flat) < .98) return false;
        const uint4 v = knot[0];
        o.light += aroundOf(v.xy) * share, o.opens = plus(o.opens, opensOf(v.zw), share);
    }
    return true;
}
// What the four knots about a pixel say of its place: those of its draw that lie nearly as it does, not all in one plane. 0:
// none does.
uint besideKnot(uint2 id, uint2 key, uint draw) {
    const uint apart = g.frame->apart;
    const uint2 n = knots(), low = id / apart;
    float2 side;
    const Plane m = planeOf(id, key, side);
    uint says = 0u;
    for (uint c = 0; c < 4; ++c) {
        const uint2 at = low + uint2(c & 1u, c >> 1);
        if (any(at >= n)) continue;
        const uint4 k = g.work[2u * (at.y * n.x + at.x) + 1u];
        if (k.z != 0u && k.w == draw && abs(along(m, float2(at * apart) + .5, asfloat(k.x)) - m.at) * m.tolerance <= 4.0 && dot(fromOctahedral(k.y, 14), m.flat) >= .8) says = max(says, k.z);
    }
    return says;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFill(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (at == 0u) groupRest = 0u, groupSome = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) {
        openLists();
        g.own[kMissing + 1u] = g.own[kMissing + 2u] = 1u;
        g.doubts[0] = g.doubts[3] = 0u;  // the knots' are answered
    }
    uint from = 0u, count = 0u, its = 0u;  // the first of the pixel's surfaces that look for themselves, and where the group lists them
    if (all(id.xy < size())) {
        const int2 p = int2(id.xy);
        const Pixel x = pixelAt(p);
        count = x.count;
        if (x.count > 1u) InterlockedMax(groupRest, x.more + x.count - 1u);
        if (x.count == 0u) {
            setLight(p, 0.0);
        } else {
            const Surface s = surfaceIn(x, p, 0u);
            Taken t = { kNoLight, (Opens)0 };
            if (!s.lit || filled(id.xy, x, s, t)) setProduct(p, kFirstSurface, t.light, t.opens), from = 1u;
        }
        if (from < count) InterlockedAdd(groupSome, count - from, its);
    }
    GroupMemoryBarrierWithGroupSync();
    // A tile's together: what looks for itself in one group is then near one another.
    if (at == 0u && groupSome != 0u) {
        uint o;
        InterlockedAdd(g.own[kMissing + 3u], groupSome, o);
        InterlockedMax(g.own[kMissing], (o + groupSome + 63u) / 64u);
        groupFirst = o;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint k = from; k < count; ++k) missing()[groupFirst + its + k - from] = uint2(id.x | id.y << 16, k);
    clearEdges(group.xy, at);
    if (at == 0u && groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csMissing(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    const bool here = id.x < g.own[kMissing + 3u];
    const uint2 what = here ? missing()[id.x] : 0u, px = uint2(what.x & 0xffffu, what.x >> 16);
    Stood stood = (Stood)0;
    bool asks = false;
    if (here) {
        const Pixel x = pixelAt(int2(px));
        const Surface s = surfaceIn(x, int2(px), what.y);
        const Taken t = takenAt(px, s, stood);
        // The knots about it have said already whether a mover is near.
        uint says = t.light.x < 0.0 ? kUnevenKnot : 0u;
        if (says == 0u && g.frame->boxes != 0u && stood.second == g.frame->weight) says = besideKnot(px, keyIn(x, what.y), stood.draw);
        if (says == kUnevenKnot) waits(px, s.index);
        else setProduct(int2(px), s.index, t.light, t.opens);
        asks = says == 0u;
    }
    doubt<false>(lane, asks, px, what.y, stood);
}
#else

// ---- rays ---------------------------------------------------------------------------------------------------------

enum Ask : uint { All, Front, Fresh };

// A pixel's place among the directions: in its block of 4 x 4 by quarters, and which of four blocks.
uint shareOf(uint2 p) {
    const uint block = (p.x & 1u | (p.y & 1u) << 1) | (p.x >> 1 & 1u | (p.y >> 1 & 1u) << 1) << 2;
    return block + 16u * (p.x >> 2 & 1u | (p.y >> 2 & 1u) << 1);
}

#ifndef KEEP
// The nearest thing that blocks a way, and what the translucent ones before it let through. Nothing: `far` stays.
struct Met {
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
uint takes(uint draw, uint triangle, float2 corner, float3x4 placed, float t) {
    const uint word = after(g.frame)[g.frame->through + draw];
    return imaged(word) ? takenAt(uint64_t(g.frame), word, triangle, corner, placed, .11 * t) : word;
}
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
void add(inout Layers l, float t, uint take, float reach) {
    ++l.count, l.all = min(l.all + take, kTakesAll);
    [ForceUnroll] for (uint k = 0; k < 4; ++k)
        if (t < l.at[k] || (t == l.at[k] && take < l.take[k])) {
            const float u = l.at[k];
            const uint other = l.take[k];
            l.at[k] = t, l.take[k] = take, t = u, take = other;
        }
    if (t < reach) l.restAt = min(l.restAt, t), l.rest = min(l.rest + take, kTakesAll);
}
// Those before `end`.
Layers layersTo(CastScene scene, float3 from, float3 way, float end, float reach) {
    Layers l = noLayers();
    RayQuery<RAY_FLAG_CULL_OPAQUE> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, g.frame->mask, rayOf(from, way, end));
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && q.CandidateTriangleRayT() < end) {
            const float t = q.CandidateTriangleRayT();
            const uint take = takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), t);
            if (take != 0u) add(l, t, take, reach);
        }
    return l;
}
#endif
// What of a fill a thing that lets nothing through leaves where it stands `t` off.
float leaves(float t, float reach) { return t < reach ? .5 * t / reach : 1.0; }
Met meet(CastScene scene, float3 from, float3 way) {
    const RayDesc r = rayOf(from, way, 1e6);
    Met o;
    o.through = 1.0, o.far = 1e9, o.near = 1e9;
    const float reach = g.frame->reach;
#ifdef GLASS
    // Layers count only before what blocks, which is known last: a few wait for it, and past those the way is asked again.
    Layers l = noLayers();
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, g.frame->mask, r);
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            const float t = q.CandidateTriangleRayT();
            const uint take = takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectToWorld3x4(), t);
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
    q.TraceRayInline(scene, RAY_FLAG_NONE, g.frame->mask, r);
    q.Proceed();
#endif
    o.blocked = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    if (o.blocked) o.far = q.CommittedRayT(), o.near = min(o.near, o.far);
    o.fill = leaves(o.far, reach);
#ifdef GLASS
    if (l.count > 4u) l = layersTo(scene, from, way, o.far, reach);
    float seen = 1.0, fill = 0.0;
    uint took = l.count > 4u ? l.all : 0u;
    for (uint k = 0; k < 4u; ++k) {
        if (l.at[k] >= o.far) break;
        if (l.count <= 4u) took = min(took + l.take[k], kTakesAll);
        fill += seen * (1.0 - lets(l.take[k])) * leaves(l.at[k], reach), seen *= lets(l.take[k]);
    }
    if (l.restAt < o.far) fill += seen * (1.0 - lets(l.rest)) * leaves(l.restAt, reach), seen *= lets(l.rest);
    o.fill = fill + seen * o.fill, o.through = lets(took);
#endif
    return o;
}

struct Rays {
    Found sum;
    Opens under;       // of the ways under the triangle's own plane, of which nothing is said
    float2 wide, met;  // how near what is in the way stands (nearness), summed; and how many
};
float3 bands(float up) { return up < 0.0 ? float3(0, 0, 1) : float3(up, 1.0 - up, 0); }
float skyPast(Met m) { return m.blocked ? 0.0 : m.through; }
// How a distance goes into the mean over a block's rays that says how wide neighbours may share. A plain mean follows the
// far things, and a wall's shade at its foot is then spread as wide as the far trees'; the mean of 1 / sqrt follows the near.
float nearness(float d) { return rsqrt(max(d, 1e-4)); }
void ask(Spot s, float3x3 axes, float2 turn, SkyPoint a, inout Rays o) {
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
    const Met m = meet(g.scene, from, way);
    o.sum.out += band * skyPast(m), o.sum.free += m.fill, o.sum.opens = plus(o.sum.opens, says, a.weight * skyPast(m));
    if (m.near < 1e9) {
        o.wide += float2(nearness(m.near), m.near < reach ? nearness(m.near) : 0.0);
        o.met += float2(1.0, m.near < reach ? 1.0 : 0.0);
    }
}
Rays rayed(Spot s, uint first, uint count, float2 turn = float2(1, 0)) {
    const float3x3 axes = openFrame(s.normal);
    Rays o = {};
    for (uint q = 0; q < count; ++q) ask(s, axes, turn, g.frame->point[(first + q) % kPoints], o);
    const float asked = o.sum.asked.x + o.sum.asked.y + o.sum.asked.z;
    // Those under the plane are as open as the others are.
    if (asked > 0.0) o.sum.opens = plus(o.sum.opens, o.under, (o.sum.out.x + o.sum.out.y + o.sum.out.z) / asked);
    o.sum.opens = times(o.sum.opens, 1.0 / float(count));
    o.sum.out /= float(count), o.sum.free /= float(count), o.sum.asked /= float(count), o.sum.whole /= float(count);
    return o;
}

groupshared float2 groupLow[64], groupHigh[64], groupWide[64], groupMet[64];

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

void askTile<let W : Ask>(uint2 tile, uint2 lane, uint at) {
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint2 id = tile * 8u + lane;
    if (W == Ask::All && all(id == 0u)) openLists();
    float2 low = 1.0, high = 0.0, wide = 0.0, met = 0.0;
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
            Rays r = {};
            if (s.lit) r = rayed(spotOf(id, s), share * g.frame->rays, g.frame->rays, W == Ask::All ? turnOf(tile) : float2(1, 0));
            keepFound(workAt(p, s.index), r.sum);
            if (!s.lit) continue;
            const float2 v = openness(r.sum);
            low = min(low, v), high = max(high, v);
            wide += r.wide, met += r.met;
        }
    }
    groupLow[at] = low, groupHigh[at] = high, groupWide[at] = wide, groupMet[at] = met;
    GroupMemoryBarrierWithGroupSync();
    if (W == Ask::All && at == 0u && groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
    if (at >= 4u) return;
    const uint2 quarter = uint2(at & 1u, at >> 1);
    low = 1.0, high = 0.0, wide = 0.0, met = 0.0;
    for (uint y = 0; y < 4; ++y)
        for (uint x = 0; x < 4; ++x) {
            const uint q = quarter.x * 4u + x + (quarter.y * 4u + y) * 8u;
            low = min(low, groupLow[q]), high = max(high, groupHigh[q]);
            wide += groupWide[q], met += groupMet[q];
        }
    const uint2 b = tile * 2u + quarter;
    const float2 off = select(met > 0.0, max(met * met / max(wide * wide, 1e-12), 1e-4), float2(0.0));
    if (all(b < blocks())) setEdge(b, select(high - low > 2e-3, off, -off));
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAskAll(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { askTile<Ask::All>(group.xy, lane.xy, at); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csAskFront(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { askTile<Ask::Front>(tileAt(kAsk, group.x), lane.xy, at); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csAskFresh(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { askTile<Ask::Fresh>(tileAt(kAsk, group.x), lane.xy, at); }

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
            const float2 v = edgeAt(q), w = max(d.x * d.y, 1e-3) * select(v > 0.0, float2(1.0), float2(0.0));
            sum += v * w, all += w;
        }
    return sum / max(all, 1e-6);
}

// Which of a neighbour's surfaces is this one, and how well: its point within a pixel and a half of the plane, its normal
// within some 25 degrees. None: false.
bool matching(Plane m, int2 p, out uint index, out float weight) {
    const uint2 first = g.k.Load(texel(p));
    const uint n = first.y >> 28;
    index = kFirstSurface;
    weight = 0.0;
    if (n == 0u) return false;
    weight = saturate(1.0 - abs(along(m, float2(p) + .5, asfloat(first.x)) - m.at) * m.tolerance);
    if (weight > 0.0 && dot(fromOctahedral(first.y, 14), m.flat) > .9) return true;
    if (n == 1u) return false;
    const uint more = g.more.Load(texel(p));
    for (uint j = 0; j + 1u < n; ++j) {
        const uint2 key = g.others[more + j].xy;
        weight = saturate(1.0 - abs(along(m, float2(p) + .5, asfloat(key.x)) - m.at) * m.tolerance);
        index = more + j;
        if (weight > 0.0 && dot(fromOctahedral(key.y, 14), m.flat) > .9) return true;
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

// What a neighbour lends to a surface of which the product says `asks` overhead: its rays, or what it has already as if they
// had found that, of `open`, which the one that asks would have with nothing in the way; with `Whole` its Opens too. False: nothing.
bool lent<let Whole : bool>(bool all, int2 p, uint index, float asks, float3 open, bool between, out Found o) {
    o = (Found)0;
    if (!all) {
        const float4 has = productAt(p, index);
        if (has.w < 0.0) return false;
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
// Below 0: it waits for rays.
float asksIn(bool all, int2 p, uint index) { return !roomFor(index) ? 0.0 : all ? kWaits.x : productAt(p, index).x; }
float3 openAt(bool all, Pixel x, int2 p, uint k) { return all ? 0.0 : openSky(surfaceIn(x, p, k).normal.z); }

#ifndef KEEP
static const float kFull = .8;   // of the filter's window along a line pair: under it a surface asks for itself
static const uint kCalm = 16u;   // rays that all agree are enough to ask no more

void alone(bool all, uint2 id) {
    if (any(id >= size())) return;
    const int2 p = int2(id);
    const float2 wide = wideNear(p);
    if (!any(wide > 0.0)) return;
    const Pixel x = pixelAt(p);
    for (uint k = 0; k < x.count; ++k) {
        const uint own = indexIn(x, k);
        const float asks = asksIn(all, p, own);
        if (asks >= 0.0) continue;
        const float3 open = openAt(all, x, p, k);
        const uint2 key = keyIn(x, k);
        float2 side;
        const Plane m = planeOf(id, key, side);
        float2 low = openness(unpackFound(g.work[workAt(p, own)])), high = low, cover = 1.0, part[2];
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
        uint o;
        InterlockedAdd(g.own[kOwnCount], 1u, o);
        if (o >= g.frame->list) continue;
        if ((o & 63u) == 0u) InterlockedAdd(g.own[kBandSizes + 4u * min(o / (all ? kBand : kFrameBand), (all ? kBands : kFrameBands) - 1u)], 1u);
        g.own[kOwnHead + 2u * o] = id.x | id.y << 16;
        g.own[kOwnHead + 2u * o + 1u] = k | (row ? 1u : column ? 2u : 3u) << 2;
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAloneAll(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { alone(true, tileAt(kEdge, group.x) * 8u + lane.xy); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csAlone(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { alone(false, tileAt(kEdge, group.x) * 8u + lane.xy); }

// Those that share on hold four sets of directions between them, the others all the same one: others would leave a pattern.
void own<let W : Ask>(uint id) {
    id += uint(uint64_t(g.edge)) * (W == Ask::All ? kBand : kFrameBand);
    if (id >= min(g.own[kOwnCount], g.frame->list)) return;
    const uint at = g.own[kOwnHead + 2u * id], what = g.own[kOwnHead + 2u * id + 1u];
    const uint2 px = uint2(at & 0xffffu, at >> 16);
    const int2 p = int2(px);
    const uint goes = what >> 2, set = goes == 1u ? px.x & 3u : goes == 2u ? px.y & 3u : 0u;
    const Surface s = surfaceIn(pixelAt(p), p, what & 3u);
    if (!s.lit) return;
    Rays r = rayed(spotOf(px, s), 16u * set, g.frame->own);
    r.sum.goes = goes;
    keepFound(workAt(p, s.index), r.sum);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnAll(uint3 id : SV_DispatchThreadID) { own<Ask::All>(id.x); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnFront(uint3 id : SV_DispatchThreadID) { own<Ask::Front>(id.x); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnFresh(uint3 id : SV_DispatchThreadID) { own<Ask::Fresh>(id.x); }

void gather(bool all, bool down, uint group, uint2 lane) {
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
                sum += f, opens = plus(opens, v.opens, f.x);
            }
            kept.opens = times(opens, 1.0 / sum.x);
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
                sum += f, opens = plus(opens, v.opens, f.x);
            }
            kept.opens = times(opens, 1.0 / sum.x);
            kept.out = out / sum.x, kept.asked = asked / sum.x, kept.free = free.x / sum.y, kept.whole = free.y / sum.y;
        }
        keepFound(down ? workAt(p, index) : betweenAt(p, index), kept);
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAcrossFar(uint3 id : SV_DispatchThreadID) { gatherFar(false, id.xy); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csDownFar(uint3 id : SV_DispatchThreadID) { gatherFar(true, id.xy); }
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
    const float open = saturate((v.out.x + v.out.y + v.out.z) / max(v.asked.x + v.asked.y + v.asked.z, 1e-6)), t = saturate(open * 25.0 - 24.0);
    return plus(times(v.opens, 1.0 - t), allOpen(open), t);
}
void settle(bool all, uint2 id) {
    if (any(id >= size())) return;
    const int2 p = int2(id);
    const Pixel x = pixelAt(p);
#ifdef KEEP
    // Where no light falls on the first surface it is at no depth that a surface of a frame could have.
    DescriptorHandle<RWTexture2D<uint2>>(g.keptK).Store(p, x.count == 0u || surfaceIn(x, p, 0u).lit ? x.first : uint2(asuint(1e30), x.first.y));
    const uint pixels = size().x * size().y;
    if (x.count > 1u) g.keptRest[uint(p.y) * size().x + uint(p.x)] = x.more;
    // All of the product, also where nothing shows: a frame reads it filtered (fromKey), and the sampler, which rounds its place,
    // may touch the texel beside those that were looked at. That one's weight is 0, and still a NaN there would come through.
    if (x.count == 0u) setLight(p, 0.0), setOpens(p, (Opens)0);
#endif
    for (uint k = 0; k < x.count; ++k) {
        const Surface s = surfaceIn(x, p, k);
        if (!roomFor(s.index)) continue;
        const float asks = all ? kWaits.x : (s.index == kFirstSurface ? lightBack(p) : aroundOf(g.rest[s.index].xy)).x;
        if (asks >= 0.0) continue;
        const Found found = foundAt(workAt(p, s.index));
        float4 light = s.lit ? settled(found, s.normal.z) : kNoLight;
        Opens opens = (Opens)0;
        if (s.lit) opens = settledOpens(found);
#ifdef KEEP
        if (k == 0u) {
            setLight(p, light), setOpens(p, opens);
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
void csKeep(uint3 id : SV_DispatchThreadID) { settle(true, id.xy); }
#else
[shader("compute")]
[numthreads(8, 8, 1)]
void csSettle(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { settle(false, tileAt(kAsk, group.x) * 8u + lane.xy); }
#endif
#endif  // TAKE
