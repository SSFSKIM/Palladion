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
//   what moves (Ask::Moved) a node of its own, over every second of a key view's pixels each way, of a view's surfaces. csNear: tiles where a
//                           moving thing shows or can cover much of a surface's half sphere. There a still surface asks
//                           what is taken from it, a moving one for all of its light
//   a frame (Ask::Fresh)    csKnots, csFill, csMissing: what the key views before and after it hold, less what is taken; what moves, from the
//                           node before; and the tiles where a surface finds nothing, which then asks for itself
//
// after each of which come csAsk, csEdges, csAlone, csOwn, csAcross, csDown and csSettle.
//
// While a frame is worked on its product says of a surface that waits for rays kWaits overhead, or kWaitsMoving, and of any
// other what it has, which stands beside the rays of its neighbours in the filter as it is. A surface that no light falls on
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
    float share;    // of what it finds in the light's: 1 where the ways lie by the cosine
    float pad0;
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
static const uint kSets = 16u, kPoints = 256u, kBoxes = 64u;
static const uint kMoved = 1u;  // something moves, and `now` holds what it takes and what arrives at it
static const uint kOpen = 2u;   // nothing that stands still is in anything's way: there are no key views, and none is needed
static const uint kParts = 4u;  // the product is what an open surface's light is to be multiplied by, not that light
static const uint kFront = 8u;  // the nearest see-through surfaces, which are in no key view: all of them ask as what moves does
static const float4 kWaits = float4(-1, 0, 0, 0), kWaitsMoving = float4(-2, 0, 0, 0), kNoLight = float4(0, 0, 0, -1);
static const float kOfMoving = 2.0;  // engine.sky_now adds it to the fill's part where it is a moving surface's own light

// A node's values, in stream memory; sky.h's Frame. After it, by `draws` and `through`, two tables: view3d::chunk_draws,
// with the upper bit of a draw that moves; and view3d::Takes (rays/let_by.slang), where some caster is translucent or has holes.
struct SkyFrame {
    SurfaceCamera camera;
    uint rays;        // of a surface, shared with neighbours: 4
    uint own;         // of a surface that asks for itself
    uint mask;        // the shutter's moments that the view shows
    uint room;        // records of the pixels' other surfaces
    uint list;        // surfaces that may ask for themselves
    uint keys;        // key views: 0 to 2
    uint boxes;       // things that move
    uint draws;       // where that table begins, in words from the end of this
    float reach;      // metres: what stands further off takes nothing of a fill
    float weight;     // of the second key view
    uint through;     // as `draws`; 0: nothing is translucent
    uint flags;       // kMoved, kOpen, kParts
    uint by;          // the view's surfaces are those of every `by`th pixel each way
    uint carry;       // as `draws`: three rows a draw, which take a point of its to where it was in the view that `now` is of;
                      // 0: nothing has moved since
    uint apart;       // csKnots looks light up at every so many pixels each way: 2 or 4
    uint sets;        // as `draws`, a key view's: kSets times kPoints points of its own
    KeyPlace key[2];
    KeyPlace now;     // the view that holds what moves
    MoverBox box[kBoxes];
    SkyPoint point[kPoints];
};
uint* after(SkyFrame* f) { return (uint*)(f + 1); }
SkyPoint* setOf(uint k) { return (SkyPoint*)(after(g.frame) + g.frame->sets) + k * kPoints; }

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
    return uint4(halves(v.out.xy), halves(float2(v.out.z, v.free)), halves(v.asked.xy), halves(float2(v.asked.z, 0.0)) | uint(saturate(v.whole * .5) * 16383.0 + .5) << 16 | v.goes << 30);
}
Found unpackFound(uint4 w) {
    Found o;
    const float2 low = floats(w.y);
    o.out = float3(floats(w.x), low.x);
    o.free = low.y;
    o.asked = float3(floats(w.z), floats(w.w).x);
    o.whole = float(w.w >> 16 & 0x3fffu) / 8191.5;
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
    uint* edge;     // by 4 x 4: how far off what is in the way stands, metres, two halves: for the sky, for a fill. Less than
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
#elif defined(KEEP)
    uint2 keptK;
    uint* keptRest;
#else
    CastScene scene;   // all that casts
    CastScene moving;  // of that, what moves, and what stands still
    CastScene still;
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

static const uint kHead = 16u, kOwnHead = 16u;         // words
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
    g.own[1] = g.own[2] = 1u;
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
uint drawOf(Surface s) { return drawIn(after(g.frame) + g.frame->draws, s.triangle); }  // the upper bit: it moves
// Whether a surface's light is asked for by itself, and not taken from a key view.
bool ofItsOwn(uint draw) { return draw >> 31 != 0u || (g.frame->flags & kFront) != 0u; }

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
            add(o, lights.Load(int3(q.at, 0)), opensAt(of->nowA, of->nowB, q.at), q.share * w, moving);
            continue;
        }
        if (n == 1u) continue;
        const uint more = mores.Load(there);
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
// A moving surface goes to where it was in that view.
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
    const float3x3 turn = float3x3(row[0].xyz, row[1].xyz, row[2].xyz);
    at = mul(turn, at) + float3(row[0].w, row[1].w, row[2].w);
    // Its plane by two ways along it, which any matrix takes with it.
    const float3 a = normalize(abs(flat.z) < .7 ? cross(flat, float3(0, 0, 1)) : cross(flat, float3(1, 0, 0))), b = cross(flat, a);
    const float3 n = cross(mul(turn, a), mul(turn, b));
    if (dot(n, n) > 0.0) flat = normalize(n);
}

struct Taken {
    float4 light;  // kWaits: nothing has it
    Opens opens;
};
Taken takenAt(uint2 id, Surface s) {
    SkyFrame* f = g.frame;
    Taken o = { kNoLight, (Opens)0 };
    if (!s.lit) return o;
    const Spot spot = spotOf(id, s);
    float4 taken = 0.0;  // from a still surface; or a moving one's whole light
    Opens less = (Opens)0;
    bool done = false;
    if ((f->flags & kMoved) != 0u) {
        const uint draw = drawOf(s);
        done = ofItsOwn(draw);
        float3 at = spot.at, flat = spot.flat;
        if (done) carried(draw & 0x7fffffffu, s.triangle, at, flat);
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
        o.light = max(float4(openSky(s.normal.z), 1.0) - taken, 0.0), o.opens = plus(allOpen(1.0), less, -1.0);
    } else {
        FromKey a = {}, b = {};
        if (f->keys != 0u) {
            const float larger = max(float(f->camera.width) / float(f->key[0].camera.width), 1.0);
            const float tolerance = 1.0 / (length(spot.across) * 1.5 * larger + spot.off);
            a = fromKey(0u, spot, tolerance);
            if (f->keys > 1u) b = fromKey(1u, spot, tolerance);
        }
        const bool first = a.found > .2, second = b.found > .2;
        o.light = kWaits;
        if (!first && !second) return o;
        const float ca = first ? saturate((a.found - .2) * 4.0 + .001) * (1.0 - f->weight) : 0.0, cb = second ? saturate((b.found - .2) * 4.0 + .001) * f->weight : 0.0;
        const float t = !second ? 0.0 : !first ? 1.0 : cb / (ca + cb);
        const float u = (1.0 - t) / max(a.found, 1e-6), v = t / max(b.found, 1e-6);
        o.light = max(a.light * u + b.light * v - taken, 0.0), o.opens = plus(plus(times(a.opens, u), b.opens, v), less, -1.0);
    }
    return o;
}

// The light of a surface changes little from a pixel to the next, and a key view has fewer of them than a large picture. So
// csKnots looks it up at every `apart`th pixel each way, and csFill gives a pixel between four that are its own surface what
// they have. One that is not between such, and the surfaces behind a pixel's first, are listed and look for themselves.
//   work: two words of 16 bytes a knot, its light and Opens and then its surface's k and what it is; then the list, pixel and
//   surface, 8 bytes each
static const uint kKnot = 1u, kKnotOwn = 2u;  // what a knot is, or 0: nothing. The second: its light is of its own (ofItsOwn)
uint2 knots() { return (size() - 1u) / g.frame->apart + 1u; }
uint2* missing() {
    const uint2 n = knots();
    return (uint2*)(g.work + 2u * n.x * n.y);
}
uint knotOf(Surface s) { return kKnot | ((g.frame->flags & kMoved) != 0u && ofItsOwn(drawOf(s)) ? kKnotOwn : 0u); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csKnots(uint3 id : SV_DispatchThreadID) {
    const uint2 n = knots(), p = id.xy * g.frame->apart;
    if (any(id.xy >= n)) return;
    uint4* to = g.work + 2u * (id.y * n.x + id.x);
    const Pixel x = pixelAt(int2(p));
    to[1] = 0u;
    if (x.count == 0u) return;
    const Surface s = surfaceIn(x, int2(p), 0u);
    if (!s.lit) return;
    const Taken t = takenAt(p, s);
    if (t.light.x < 0.0) return;
    to[0] = uint4(packAround(t.light), packOpens(t.opens));
    to[1] = uint4(x.first, knotOf(s), 0u);
}
bool filled(uint2 id, Pixel x, Surface s, out Taken o) {
    o = (Taken)0;
    const uint apart = g.frame->apart, is = knotOf(s);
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
        if (k.z != is || abs(along(m, float2(at * apart) + .5, asfloat(k.x)) - m.at) * m.tolerance > 1.0 || dot(fromOctahedral(k.y, 14), m.flat) < .98) return false;
        const uint4 v = knot[0];
        o.light += aroundOf(v.xy) * share, o.opens = plus(o.opens, opensOf(v.zw), share);
    }
    return true;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFill(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) {
        openLists();
        g.own[kMissing + 1u] = g.own[kMissing + 2u] = 1u;
    }
    if (all(id.xy < size())) {
        const int2 p = int2(id.xy);
        const Pixel x = pixelAt(p);
        if (x.count > 1u) InterlockedMax(groupRest, x.more + x.count - 1u);
        uint from = 0u;  // the first of the pixel's surfaces that look for themselves
        if (x.count == 0u) {
            setLight(p, 0.0);
        } else {
            const Surface s = surfaceIn(x, p, 0u);
            Taken t = { kNoLight, (Opens)0 };
            if (!s.lit || filled(id.xy, x, s, t)) setProduct(p, kFirstSurface, t.light, t.opens), from = 1u;
        }
        if (from < x.count) {
            uint o;
            InterlockedAdd(g.own[kMissing + 3u], x.count - from, o);
            const uint groups = (o + x.count - from + 63u) / 64u;
            InterlockedMax(g.own[kMissing], groups);
            for (uint k = from; k < x.count; ++k) missing()[o + k - from] = uint2(id.x | id.y << 16, k);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    clearEdges(group.xy, at);
    if (at == 0u && groupRest != 0u) InterlockedMax(g.own[kOwnRest], groupRest);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csMissing(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.own[kMissing + 3u]) return;
    const uint2 what = missing()[id.x], px = uint2(what.x & 0xffffu, what.x >> 16);
    const Surface s = surfaceIn(pixelAt(int2(px)), int2(px), what.y);
    const Taken t = takenAt(px, s);
    setProduct(int2(px), s.index, t.light, t.opens);
    if (t.light.x >= 0.0) return;
    // Its tile asks. The first to say so lists it, by a mark in one of its edges, which the asking writes.
    const uint2 tile = px / 8u;
    uint before;
    InterlockedOr(g.edge[tile.y * 2u * blocks().x + tile.x * 2u], 1u, before);
    if (before == 0u) list(kAsk, tile);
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
    uint got;          // by ray, the first 32: it met no end
};
float3 bands(float up) { return up < 0.0 ? float3(0, 0, 1) : float3(up, 1.0 - up, 0); }
float skyPast(Met m) { return m.blocked ? 0.0 : m.through; }
// How a distance goes into the mean over a block's rays that says how wide neighbours may share. A plain mean follows the
// far things, and a wall's shade at its foot is then spread as wide as the far trees'; the mean of 1 / sqrt follows the near.
float nearness(float d) { return rsqrt(max(d, 1e-4)); }
void ask(Ask whose, bool moving, Spot s, float3x3 axes, SkyPoint a, inout Rays o) {
    const float3 about = a.way, way = mul(about, axes);
    const Opens says = opensAlong(about);
    // Under the triangle's own plane there is only the surface itself. Where a smooth normal leans out, that is no shade.
    if (dot(way, s.flat) <= 0.0) {
        o.under = plus(o.under, says, a.weight);
        return;
    }
    const float3 from = s.start(float2(a.x, a.y));
    const float3 band = bands(way.z) * a.share;
    const float reach = g.frame->reach;
    o.sum.asked += band, o.sum.whole += a.share;
    if (whose == Ask::Moved && !moving) {
        const Met m = meet(g.moving, from, way);
        if (!m.blocked && m.through >= 1.0) return;
        Met still;
        still.through = still.fill = 1.0, still.far = still.near = 1e9, still.blocked = false;
        if ((g.frame->flags & kOpen) == 0u) still = meet(g.still, from, way);
#ifdef GLASS
        const Met both = meet(g.scene, from, way);  // the layers of the one stand between those of the other
#else
        const Met both = still.far <= m.far ? still : m;
#endif
        const float sky = skyPast(still) - skyPast(both), fill = still.fill - both.fill;
        if (sky <= 0.0 && fill <= 0.0) return;
        o.sum.out += band * max(sky, 0.0), o.sum.free += max(fill, 0.0) * a.share, o.sum.opens = plus(o.sum.opens, says, a.weight * max(sky, 0.0));
        o.wide += float2(nearness(m.near), nearness(min(m.near, reach))), o.met += 1.0;
        return;
    }
    const Met m = meet(g.scene, from, way);
    if (skyPast(m) > 0.0) o.got |= 1u;
    o.sum.out += band * skyPast(m), o.sum.free += m.fill * a.share, o.sum.opens = plus(o.sum.opens, says, a.weight * skyPast(m));
    if (m.near < 1e9) {
        o.wide += float2(nearness(m.near), m.near < reach ? nearness(m.near) : 0.0);
        o.met += float2(1.0, m.near < reach ? 1.0 : 0.0);
    }
}
Rays rayed(Ask whose, bool moving, Spot s, SkyPoint* points, uint first, uint count) {
    const float3x3 axes = openFrame(s.normal);
    Rays o = {};
    for (uint q = 0; q < count; ++q) {
        o.got <<= 1;
        ask(whose, moving, s, axes, points[(first + q) % kPoints], o);
    }
    const float each = whose == Ask::Moved && !moving ? felt(s) : 1.0, asked = o.sum.asked.x + o.sum.asked.y + o.sum.asked.z;
    // Those under the plane are as open as the others are.
    if (asked > 0.0) o.sum.opens = plus(o.sum.opens, o.under, (o.sum.out.x + o.sum.out.y + o.sum.out.z) / asked);
    o.sum.opens = times(o.sum.opens, each / float(count));
    o.sum.out *= each / float(count), o.sum.free *= each / float(count), o.sum.asked /= float(count), o.sum.whole /= float(count);
    return o;
}

groupshared float2 groupLow[64], groupHigh[64], groupWide[64], groupMet[64];

// How much of the light gets to it, for the sky and for a fill: what an edge is told by.
float2 openness(Found v) {
    return float2(v.out.x + v.out.y + v.out.z, v.free) / max(float2(v.asked.x + v.asked.y + v.asked.z, v.whole), 1e-3);
}

// Each pixel of a key view's 4 x 4 asks a few directions of another set, sixteen of them, and each block of 4 x 4 another few
// of each: what the filter puts together about any pixel then has all sets in it. What light comes through a small opening far
// off is else found by a few of 256 directions, by more or fewer of them from place to place, and that shows as blotches.
uint inFour(uint2 p) { return p.x & 3u | (p.y & 3u) << 2; }
// The ways that light came along to a key view's tile, no more than kWays of them and evenly from all that did: how many, and
// each in 32 bits; and by csAskMore two words of each, an ellipse about it (Cone). That and csOwnAll look along these again.
static const uint kWays = 32u;
uint* waysOf(uint2 tile) { return (uint*)(g.work + 2u * besides()) + (3u * kWays + 1u) * (tile.y * tilesOf().x + tile.x); }
uint toldWay(float3 w) {
    const float2 p = w.xy / (abs(w.x) + abs(w.y) + abs(w.z));
    const float2 q = w.z >= 0.0 ? p : (1.0 - abs(p.yx)) * select(p >= 0.0, float2(1.0), float2(-1.0));
    const uint2 v = uint2(saturate(q * .5 + .5) * 65535.0 + .5);
    return v.x | v.y << 16;
}
float3 wayTold(uint v) {
    const float2 q = float2(v & 0xffffu, v >> 16) / 65535.0 * 2.0 - 1.0;
    float3 w = float3(q, 1.0 - abs(q.x) - abs(q.y));
    if (w.z < 0.0) w.xy = (1.0 - abs(w.yx)) * select(w.xy >= 0.0, float2(1.0), float2(-1.0));
    return normalize(w);
}
groupshared uint groupGot[64];
void askTile<let W : Ask>(uint2 tile, uint2 lane, uint at) {
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint2 id = tile * 8u + lane;
    if (W == Ask::All && all(id == 0u)) openLists();
    float2 low = 1.0, high = 0.0, wide = 0.0, met = 0.0;
    uint got = 0u;  // of the pixel's first surface
    if (all(id < size())) {
        const int2 p = int2(id);
        const Pixel x = pixelAt(p);
        const uint2 block = id >> 2;
        const bool all = W == Ask::All;
        const uint first = (all ? inFour(id) + 16u * ((block.x ^ block.y) >> 2 & 1u) : shareOf(id)) * g.frame->rays;
        SkyPoint* points = all ? setOf(inFour(block)) : &g.frame->point[0];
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
            if (s.lit) r = rayed(W, W == Ask::Moved && ofItsOwn(drawOf(s)), spotOf(id, s), points, first, g.frame->rays);
            keepFound(workAt(p, s.index), r.sum);
            if (!s.lit) continue;
            if (k == 0u) got = r.got;
            const float2 v = openness(r.sum);
            low = min(low, v), high = max(high, v);
            wide += r.wide, met += r.met;
        }
    }
    groupLow[at] = low, groupHigh[at] = high, groupWide[at] = wide, groupMet[at] = met;
    if (W == Ask::All) groupGot[at] = got;
    GroupMemoryBarrierWithGroupSync();
    if (W == Ask::All) {
        uint before = 0u, of = 0u;
        [ForceUnroll] for (uint q = 0; q < 64u; ++q) before += q < at ? countbits(groupGot[q]) : 0u, of += countbits(groupGot[q]);
        const uint many = min(of, kWays);
        uint* ways = waysOf(tile);
        if (at == 0u) ways[0] = many;
        if (got != 0u) {
            const int2 p = int2(id);
            const float3x3 axes = openFrame(spotOf(id, surfaceIn(pixelAt(p), p, 0u)).normal);
            const uint2 block = id >> 2;
            const uint first = (inFour(id) + 16u * ((block.x ^ block.y) >> 2 & 1u)) * g.frame->rays;
            for (uint q = 0; q < g.frame->rays; ++q) {
                if ((got >> (g.frame->rays - 1u - q) & 1u) == 0u) continue;
                const uint place = (before * many + of - 1u) / of;  // the first of those whose turn is here
                if (place < many && place * of / many == before) ways[1u + place] = toldWay(mul(setOf(inFour(block))[(first + q) % kPoints].way, axes));
                ++before;
            }
        }
    }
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
void csAskMoved(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { askTile<Ask::Moved>(tileAt(kAsk, group.x), lane.xy, at); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csAskFresh(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) { askTile<Ask::Fresh>(tileAt(kAsk, group.x), lane.xy, at); }

// Where a key view's tile gets little of the sky, as deep in a room, what gets there comes through small openings, which a
// few of all directions meet by chance; and what is missing or too much there shows as blotches, in the dark from a third of
// a code on. So its pixels' first surfaces ask again: kEven rays over the half sphere and kAlong near the ways that light came
// along to this tile and those about it, each ray counted by how likely either sort was to go its way (Veach's balance), which
// takes nothing from what a way brings and adds nothing.
static const uint kEven = 8u, kAlong = 40u;
static const float kDark = .2, kKnown = .04;
groupshared float2 groupGets[64];  // of the sky's light; and of the half sphere
groupshared uint groupRaw[64];
groupshared float3 groupFaces[64];
// About a way an ellipse on the plane that touches the sphere there, along the ways beside it: a window's or a slit's part.
struct Cone {
    float3 way, x, y;  // the ellipse's axes, each as long as one over its half axis
};
groupshared Cone groupWay[64];
struct Along {
    float4 aside;
    uint first, rays, many;  // of the sequence, and how many of it; and how many ways
};
Along along(uint seed, uint first, uint rays, uint many) {
    Along o;
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
        seed ^= seed >> 15, seed *= 0x2c1b3c6du, seed ^= seed >> 12, seed *= 0x297a2d39u, seed ^= seed >> 15;
        o.aside[i] = float(seed >> 8) / 16777216.0;
    }
    o.first = first, o.rays = rays, o.many = many;
    return o;
}
Cone wayOf<let Group : bool>(uint* ways, uint k) {
    if (Group) return groupWay[k];
    Cone o;
    const float2 over = floats(ways[1u + 2u * kWays + k]);
    o.way = wayTold(ways[1u + k]);
    const float3 x = wayTold(ways[1u + kWays + k]);
    o.x = x * over.x, o.y = cross(o.way, x) * over.y;
    return o;
}
static const uint kBeside = 8u;
struct Beside {
    float cosine[kBeside];
    uint which[kBeside];
};
void beside(inout Beside best, float c, uint k) {  // the nearest, the last of them the furthest
    [ForceUnroll] for (uint i = 0; i < kBeside; ++i) {
        const float was = best.cosine[i];
        const uint one = best.which[i];
        const bool nearer = c > was;
        best.cosine[i] = nearer ? c : was, best.which[i] = nearer ? k : one;
        c = nearer ? was : c, k = nearer ? one : k;
    }
}
// Twice as far as the ways beside it lie in the mean, that ellipses cover what is open several times over.
Cone coneOf(float3 way, float4 of, float3x3 axes) {
    float3 spread = of.xyz / max(of.w, 1.0);
    if (of.w < 3.0) spread.xy += .002;  // too few to tell
    const float middle = (spread.x + spread.y) * .5, off = length(float2((spread.x - spread.y) * .5, spread.z));
    const float2 half = clamp(2.0 * sqrt(max(float2(middle + off, middle - off), 0.0)), .002, .8);
    const float t = .5 * atan2(2.0 * spread.z, spread.x - spread.y);
    const float3 x = cos(t) * axes[0] + sin(t) * axes[1];
    Cone o = { way, x / half.x, cross(way, x) / half.y };
    return o;
}
float3 spreadBy(float3 way, float3 other, float3x3 axes) {
    const float2 p = float2(dot(axes[0], other), dot(axes[1], other)) / max(dot(way, other), .1);
    return float3(p * p, p.x * p.y);
}
// A surface's light by `rays` of `points` and by those of `f` along `ways`, or the group's; `has`: what is known of it. `known`:
// thousands of rays have looked for the ways, and one that none of them comes near is left out: a ray that finds it would be a
// light spot in the dark.
Found again<let Group : bool>(Spot spot, Found has, uint* ways, bool known, Along f, SkyPoint* points, uint first, uint rays) {
    const float3x3 axes = openFrame(spot.normal);
    float3 out = 0.0, asked = 0.0;
    float free = 0.0, whole = 0.0;
    Opens opens = {}, under = {};
    for (uint n = 0; n < rays + f.rays; ++n) {
        float3 way, about;
        float2 off;
        float share = 0.0, weight = 0.0;
        if (n < rays) {
            const SkyPoint a = points[(first + n) % kPoints];
            about = a.way, way = mul(about, axes), off = float2(a.x, a.y), share = a.share, weight = a.weight;
        } else {
            const uint4 step = uint4(0xdb4f0b91u, 0xbbe05633u, 0xa0f2ec75u, 0x89e18285u);  // of the sequence R4
            const float4 u = frac(f.aside + float4((step * (f.first + n - rays + 1u)) >> 8) / 16777216.0);
            const Cone c = wayOf<Group>(ways, min(uint(u.x * float(f.many)), f.many - 1u));
            const float r = sqrt(u.y), t = 6.28318531 * u.z;
            way = normalize(c.way + c.x * (r * cos(t) / dot(c.x, c.x)) + c.y * (r * sin(t) / dot(c.y, c.y)));
            about = mul(axes, way), off = float2(u.w, frac(u.x * float(f.many))) - .5;
        }
        const Opens says = opensAlong(about);
        if (dot(way, spot.flat) <= 0.0) {
            under = plus(under, says, weight);
            continue;
        }
        if (about.z <= 0.0) continue;
        const float3 band = bands(way.z);
        asked += band * share, whole += share;
        const Met m = meet(g.scene, spot.start(off), way);
        const float past = skyPast(m);
        free += m.fill * share;
        if (past <= 0.0) continue;
        float near = 0.0;
        for (uint k = 0; k < f.many; ++k) {
            const Cone c = wayOf<Group>(ways, k);
            const float d = dot(way, c.way);
            const float2 e = float2(dot(way, c.x), dot(way, c.y));
            if (d > 0.0 && dot(e, e) <= 1.0002 * d * d) near += sqrt(dot(c.x, c.x) * dot(c.y, c.y)) / (d * d * d);
        }
        if (known && near == 0.0) continue;
        const float likely = float(rays) * (2.0 * about.z + 1.0) / 12.5663706 + float(f.rays) * near / (3.14159265 * float(f.many));
        out += band * (past * about.z / 3.14159265 / likely), opens = plus(opens, says, past / likely);
    }
    // What says nothing of the ways that light came along, both times' rays say together.
    const float before = Group ? float(g.frame->rays) : 0.0, all = before + float(rays);
    has.asked = (has.asked * before + asked) / all, has.whole = (has.whole * before + whole) / all, has.free = (has.free * before + free) / all;
    const float full = has.asked.x + has.asked.y + has.asked.z;
    has.out = out, has.opens = full > 0.0 ? plus(opens, under, (out.x + out.y + out.z) / full / float(rays)) : opens;
    return has;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAskMore(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    const int2 p = int2(id.xy);
    Pixel x = {};
    if (all(id.xy < size())) x = pixelAt(p);
    Found has = {};
    Spot spot = {};
    if (x.count != 0u) has = foundAt(workAt(p, kFirstSurface));
    if (has.whole > 0.0) spot = spotOf(id.xy, surfaceIn(x, p, 0u));
    groupFaces[at] = spot.normal;
    groupGets[at] = has.whole > 0.0 ? float2(openness(has).x, max(has.opens.a.x, 0.0) / kAllOpen) : float2(-1.0);
    // Seven of each of nine tiles.
    const int2 there = int2(group.xy) + int2(int(at / 7u % 3u) - 1, int(at / 21u) - 1);
    uint raw = 0u;
    if (at < 63u && all(there >= 0) && all(there < int2(tilesOf()))) {
        uint* ways = waysOf(uint2(there));
        const uint many = ways[0], k = at % 7u;
        if (many > k) raw = ways[1u + (many > 7u ? (2u * k + 1u) * many / 14u : k)];
    }
    groupRaw[at] = raw;
    GroupMemoryBarrierWithGroupSync();
    float2 sum = 0.0;
    float of = 0.0;
    uint many = 0u, before = 0u;
    float3 faces = 0.0;
    [ForceUnroll] for (uint q = 0; q < 64u; ++q) {
        if (groupGets[q].x >= 0.0) sum += groupGets[q], of += 1.0, faces += groupFaces[q];
        before += q < at && groupRaw[q] != 0u ? 1u : 0u, many += groupRaw[q] != 0u ? 1u : 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    if (raw != 0u) groupRaw[before] = raw;
    GroupMemoryBarrierWithGroupSync();
    if (many == 0u || sum.x > kDark * of) return;
    if (at < many) {
        const float3 way = wayTold(groupRaw[at]);
        Beside best;
        [ForceUnroll] for (uint i = 0; i < kBeside; ++i) best.cosine[i] = -1.0, best.which[i] = 64u;
        for (uint k = 0; k < many; ++k)
            if (k != at) beside(best, dot(way, wayTold(groupRaw[k])), k);
        const float3x3 axes = openFrame(way);
        float4 spread = 0.0;
        for (uint i = 0; i < kBeside; ++i)
            if (best.which[i] != 64u) spread += float4(spreadBy(way, wayTold(groupRaw[best.which[i]]), axes), 1.0);
        groupWay[at] = coneOf(way, spread, axes);
    }
    // And the tile's own, for csOwnAll.
    uint* ways = waysOf(group.xy);
    if (at < min(ways[0], kWays)) {
        const float3 way = wayTold(ways[1u + at]);
        Beside best;
        [ForceUnroll] for (uint i = 0; i < kBeside; ++i) best.cosine[i] = -1.0, best.which[i] = 64u;
        for (uint k = 0; k < ways[0]; ++k)
            if (k != at) beside(best, dot(way, wayTold(ways[1u + k])), k);
        const float3x3 axes = openFrame(way);
        float4 spread = 0.0;
        for (uint i = 0; i < kBeside; ++i)
            if (best.which[i] != 64u) spread += float4(spreadBy(way, wayTold(ways[1u + best.which[i]]), axes), 1.0);
        const Cone c = coneOf(way, spread, axes);
        ways[1u + kWays + at] = toldWay(normalize(c.x)), ways[1u + 2u * kWays + at] = halves(float2(length(c.x), length(c.y)));
    }
    GroupMemoryBarrierWithGroupSync();
    if (has.whole <= 0.0) return;

    // Sixteen pixels' rays along the ways are one even set, and so are a tile's.
    const uint2 tile = id.xy >> 3;
    const Along f = along(tile.x * 0x9e3779b1u ^ tile.y * 0x85ebca77u, kAlong * shareOf(id.xy), kAlong, many);
    // Surfaces that face elsewhere than those beside them have ways of their own, and in a place that gets more no ray is a spot.
    const bool known = sum.x < kKnown * of && dot(faces, spot.normal) > .97 * of;
    keepFound(workAt(p, kFirstSurface), again<true>(spot, has, nullptr, known, f,
              setOf(inFour(id.xy >> 2) + 5u & 15u), kEven * (inFour(id.xy) + 16u * ((id.x ^ id.y) >> 4 & 1u)), kEven));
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
        if ((o & 63u) == 0u) InterlockedAdd(g.own[0], 1u);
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
    if (id >= min(g.own[kOwnCount], g.frame->list)) return;
    const uint at = g.own[kOwnHead + 2u * id], what = g.own[kOwnHead + 2u * id + 1u];
    const uint2 px = uint2(at & 0xffffu, at >> 16);
    const int2 p = int2(px);
    const uint goes = what >> 2, set = goes == 1u ? px.x & 3u : goes == 2u ? px.y & 3u : 0u;
    const Surface s = surfaceIn(pixelAt(p), p, what & 3u);
    if (!s.lit) return;
    const bool all = W == Ask::All;
    if (all) {  // in a dark place half of its rays go along the ways that light came along to its tile
        uint* ways = waysOf(px >> 3);
        const Found has = foundAt(workAt(p, s.index));
        if (ways[0] != 0u && openness(has).x < kDark) {
            const uint half = g.frame->own / 2u;
            Found o = again<false>(spotOf(px, s), (Found)0, ways, false, along(px.x * 0x9e3779b1u ^ px.y * 0x85ebca77u, 0u, half, ways[0]), setOf(inFour(px)), 0u, half);
            o.goes = goes;
            keepFound(workAt(p, s.index), o);
            return;
        }
    }
    Rays r = rayed(W, W == Ask::Moved && ofItsOwn(drawOf(s)), spotOf(px, s), all ? setOf(inFour(px)) : &g.frame->point[0], all ? 0u : 16u * set, g.frame->own);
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
        if (kept.goes == 0u && kept.whole > 0.0 && openness(kept).x > kDark && any(here * each > 1.0)) {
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
    if (x.count == 0u) setLight(p, 0.0);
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
        if (asks == kWaitsMoving.x) light.w += kOfMoving;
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
