//! targets spirv
// engine.light_kept: the light of a view's surfaces, read from keys (kept.h says what the product is). Of each part of the light the
// coarsest two keys answer that both show the place, whose span tells of it (span.slang), and that agree there; what lies between
// them in time is between them in amount. A place that one key alone shows says nothing of how it goes on, and isn't taken.
//
//   csKnots  the light from all round at every fourth pixel each way (parts.slang, Knots)
//   csRead   the lamps at every pixel; which pixels stand apart from the knots, and the light from all round there; what is
//            left to be asked, as bits and as lists of tiles
import palladion.gpu.push;
#include "there.slang"
#include "product.slang"

struct Level { uint before, after, map; float weight; };  // two keys; which of them its span's map is of, or kNoMap: one key alone; how far to the second
static const uint kNoMap = ~0u;
struct Read {
    uint nodes, lamps;     // of the frame's lamps' shares; a bit for each lamp that they hold, node after node
    uint levels, round;    // `round`: the light from all round is asked for too
    float apart, fine;     // by how much two keys may differ; and the knots about a pixel
    uint room, roundRoom;  // records of the other surfaces
    Level level[kMostLevels];
    Finder find;
};
struct Push {
    Read* f;
    Tables* t;
    uint4* others;
    uint* asked;
    [MayBeNull] uint* shares;  // null of what isn't asked for
    [MayBeNull] uint* sharesRest;
    [MayBeNull] uint4* knots;
    [MayBeNull] uint4* round;
    [MayBeNull] uint4* roundRest;
    [MayBeNull] uint2* work;   // by knot: its surface's k, or 0: it has no light
    uint* report;     // the most records of other surfaces that a pixel names, and how many there is room for; for who looks, how many
                      // tiles ask, of each node's lamps and of the light from all round
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kFindAt = 80u;
Finder* finder() { return (Finder*)(uint64_t(g.f) + kFindAt); }
uint2 size() { return uint2(finder()->camera.width, finder()->camera.height); }
uint2 tiles() { return (size() + 7u) / 8u; }
static const uint4 kWaits = uint4(0xbc00u, 0u, 0u, 0u), kNoLight = uint4(0u, 0xbc000000u, 0u, 0u);  // -1 overhead; -1 of a fill (around.slang)

// What the keys say of a surface: of its lamps the bits of those that are answered, and their shares; and of the light from all round.
struct Told {
    uint lamps;
    float share[kMostNodes * kLampsOfNode];
    bool has;
    RoundLight round;
};
Told told(int2 p, Surface s, uint lamps, bool round) {
    Read* f = g.f;
    Finder* find = finder();
    Told o = {};
    const float3 at = surfacePoint(&find->camera, p, s);
    const Whose whose = whoseIs(find, g.t, s.triangle);
    uint left = lamps;
    bool rest = round;
    for (uint l = 0; l < f->levels && (left != 0u || rest); ++l) {
        const Level v = f->level[l];
        const Found a = foundIn(find, g.t, v.before, whose, at, s.flat);
        if (!a.some) continue;
        Found b = a;
        uint off = 0u;
        const bool two = v.map != kNoMap;
        if (two) {
            b = foundIn(find, g.t, v.after, whose, at, s.flat);
            if (!b.some) continue;
            off = v.map == 0u ? spanAt(find, g.t->span[l], v.before, a.tile) : spanAt(find, g.t->span[l], v.after, b.tile);
        }
        const uint of = v.map == 0u ? v.before : v.after;
        for (uint m = left; m != 0u; m &= m - 1u) {
            const uint lamp = firstbitlow(m), first = partOf(find, v.before, lamp), second = partOf(find, v.after, lamp), mapped = partOf(find, of, lamp);
            if (first == kNoPart || second == kNoPart || (two && (off >> mapped & 1u) != 0u)) continue;
            float share = lampThere(find, g.t, v.before, a, first);
            if (two) {
                const float then = lampThere(find, g.t, v.after, b, second);
                if (abs(share - then) >= f->apart) continue;
                share = lerp(share, then, v.weight);
            }
            o.share[lamp] = share, o.lamps |= 1u << lamp;
        }
        left &= ~o.lamps;
        if (rest && (off & kRoundOff) == 0u) {
            RoundLight light = roundThere(g.t, v.before, a);
            bool agree = true;
            if (two) {
                const RoundLight then = roundThere(g.t, v.after, b);
                agree = apartBy(light.part, then.part) < f->apart;
                light = between(light, then, v.weight);
            }
            if (agree) o.has = true, o.round = light, rest = false;
        }
    }
    return o;
}
uint4 packed(RoundLight v) { return uint4(packAround(max(v.part, 0.0)), packOpens(v.opens)); }

uint2 surfaceKey(int2 p) { return g.k.Load(int3(p, 0)); }
Surface surfaceOf(int2 p, uint2 first, uint n) {
    if (n == 0u) return unpackSurface(first, g.s.Load(int3(p, 0)), kFirstSurface);
    const uint index = g.more.Load(int3(p, 0)) + n - 1u;
    const uint4 r = g.others[index];
    return unpackSurface(r.xy, r.zw, index);
}
Knots knotsOf() {
    Knots o = { g.knots, size() };
    return o;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csKnots(uint3 id : SV_DispatchThreadID) {
    const Knots knots = knotsOf();
    const uint2 n = knots.count();
    if (any(id.xy >= n)) return;
    const uint at = id.y * n.x + id.x;
    const int2 p = int2(id.xy * kKnotsApart);
    g.knots[knots.first() + at] = 0u, g.work[at] = 0u;
    const uint2 first = surfaceKey(p);
    if (first.y >> 28 == 0u) return;
    const Surface s = surfaceOf(p, first, 0u);
    if (!s.lit) return;
    const Told v = told(p, s, 0u, true);
    if (!v.has) return;
    g.knots[knots.first() + at] = packed(v.round);
    g.work[at] = uint2(first.x, first.y & 0xfffffffu | 1u << 28);
}

// ---- which pixels lie between four knots of their own surface (sky/around.slang, csApart) ------------------------------------------

struct Plane {
    float3 flat;
    float ahead, x, y;
    float at, tolerance;
};
float along(Plane m, float2 px, float depth) {
    const float aside = m.x * px.x + m.y * px.y;
    return finder()->camera.perspective != 0.0 ? depth * (m.ahead + aside) : depth * m.ahead + aside;
}
static const float kBits = 8.0 / 8388608.0;
Plane planeOf(uint2 p, uint2 key) {
    const SurfaceCamera c = finder()->camera;
    const float2 px = float2(p) + .5;
    Plane m;
    m.flat = fromOctahedral(key.y, 14);
    m.ahead = dot(c.ahead, m.flat), m.x = dot(c.across, m.flat), m.y = dot(c.down, m.flat);
    m.at = along(m, px, asfloat(key.x));
    float3 across, down;
    sides(c, sight(c, px), asfloat(key.x), m.flat, across, down);
    m.tolerance = 1.0 / (length(across) * 1.5 + kBits * asfloat(key.x));
    return m;
}
float nearIn(float turned) { return .25 + 2.5 * turned; }
groupshared uint2 groupKnot[9];
struct Between {
    float3 plane;
    float at, tolerance;
    uint flat;  // the normal's 28 bits, and what stands over them; 0: there is no one plane
};
groupshared Between groupBetween[4];
groupshared uint groupApart[2], groupFine, groupRest;
bool betweenOwn(uint2 id, uint2 lane, uint2 first) {
    const uint2 low = lane / kKnotsApart, part = lane - low * kKnotsApart;
    const Plane m = planeOf(id, first);
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const uint2 on = uint2(c & 1u, c >> 1), at = low + on;
        if (any(on > part)) continue;  // it counts for nothing there
        const uint2 k = groupKnot[at.y * 3u + at.x];
        if (k.y == 0u) return false;
        const float3 flat = fromOctahedral(k.y, 14);
        if (abs(along(m, float2(id - part + on * kKnotsApart) + .5, asfloat(k.x)) - m.at) * m.tolerance > nearIn(length(flat - m.flat)) || dot(flat, m.flat) < .98) return false;
    }
    return true;
}
// A cell of 4 x 4 pixels: whether its knots are of one flat thing, and whether their light changes too fast between them.
void readCell(uint2 group, uint at) {
    const uint2 corner = uint2(at & 1u, at >> 1), low = group * 2u + corner;
    const uint2 one = groupKnot[corner.y * 3u + corner.x];
    float4 least = 1e6, most = -1e6;
    bool flat = one.y != 0u;
    const Plane m = planeOf(low * kKnotsApart, one);
    const Knots knots = knotsOf();
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const uint2 on = uint2(c & 1u, c >> 1), k = groupKnot[(corner.y + on.y) * 3u + corner.x + on.x];
        if (k.y == 0u) {
            flat = false;
            continue;
        }
        flat = flat && k.y == one.y && abs(along(m, float2((low + on) * kKnotsApart) + .5, asfloat(k.x)) - m.at) * m.tolerance < nearIn(0.0);
        const float4 v = aroundOf(knots.knot(low + on).xy);
        least = min(least, v), most = max(most, v);
    }
    if (any(most - least > g.f->fine)) InterlockedOr(groupFine, 1u << at);
    const Between o = { float3(m.ahead, m.x, m.y), m.at, m.tolerance, flat ? one.y : 0u };
    groupBetween[at] = o;
}
bool isBetween(uint2 id, uint2 lane, uint2 first) {
    const uint cell = lane.x >> 2 | (lane.y >> 2) << 1;
    if ((groupFine >> cell & 1u) != 0u) return false;
    const Between of = groupBetween[cell];
    const float2 px = float2(id) + .5;
    const float aside = of.plane.y * px.x + of.plane.z * px.y, depth = asfloat(first.x);
    const float there = finder()->camera.perspective != 0.0 ? depth * (of.plane.x + aside) : depth * of.plane.x + aside;
    if (of.flat != 0u && (of.flat ^ first.y) << 4 == 0u && abs(there - of.at) * of.tolerance < nearIn(0.0)) return true;
    return betweenOwn(id, lane, first);
}

// ---- the frame's surfaces -----------------------------------------------------------------------------------------------------------

groupshared uint groupAsks[2u * kMostNodes * kLampsOfNode + 2u];
static const uint kRoundAsks = 2u * kMostNodes * kLampsOfNode;
uint packLight(float3 v) {
    const uint3 u = uint3(saturate(v) * 1023.0 + 0.5);
    return u.x | u.y << 10 | u.z << 20;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csRead(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    Read* f = g.f;
    if (at < kRoundAsks + 2u) groupAsks[at] = 0u;
    if (at == 0u) groupRest = groupFine = groupApart[0] = groupApart[1] = 0u;
    const bool round = f->round != 0u;
    if (at < 9u) {
        const uint2 k = group.xy * 2u + uint2(at % 3u, at / 3u), n = knotsOf().count();
        groupKnot[at] = !round || any(k >= n) ? uint2(0u) : g.work[k.y * n.x + k.x];
    }
    GroupMemoryBarrierWithGroupSync();
    if (round && at < 4u) readCell(group.xy, at);
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy < size())) {
        const int2 p = int2(id.xy);
        const uint2 first = surfaceKey(p);
        const uint count = first.y >> 28, plane = size().x * size().y, pixel = id.y * size().x + id.x;
        if (count == 0u) {
            for (uint node = 0; node < f->nodes; ++node) g.shares[node * plane + pixel] = packLight(1.0);
        }
        if (count > 1u) InterlockedMax(groupRest, g.more.Load(int3(p, 0)) + count - 1u);
        uint asks = 0u;
        bool waits = false;
        for (uint n = 0; n < count; ++n) {
            const Surface s = surfaceOf(p, first, n);
            bool look = round;
            if (round && n == 0u) {
                look = !isBetween(id.xy, lane.xy, first);
                if (look) InterlockedOr(groupApart[lane.y >> 2], 1u << (lane.x | (lane.y & 3u) << 3));
            }
            Told v = {};
            if (s.lit) v = told(p, s, f->lamps, look);
            else v.lamps = f->lamps;  // it asks for none, and has all of it
            asks |= f->lamps & ~v.lamps;
            for (uint node = 0; node < f->nodes; ++node) {
                float3 three;
                [ForceUnroll] for (uint k = 0; k < kLampsOfNode; ++k) three[k] = s.lit && (f->lamps >> (kLampsOfNode * node + k) & 1u) != 0u ? v.share[kLampsOfNode * node + k] : 1.0;
                const uint w = packLight(three);
                if (n == 0u) g.shares[node * plane + pixel] = w;
                else if (s.index < f->room) g.sharesRest[node * f->room + s.index] = w;
            }
            if (look) {
                const uint4 w = !s.lit ? kNoLight : v.has ? packed(v.round) : kWaits;
                if (s.lit && !v.has) waits = true;
                if (n == 0u) g.round[pixel] = w;
                else if (s.index < f->roundRoom) g.roundRest[s.index] = w;
            }
        }
        const uint word = lane.y >> 2, bit = 1u << (lane.x | (lane.y & 3u) << 3);
        for (uint m = asks; m != 0u; m &= m - 1u) InterlockedOr(groupAsks[2u * firstbitlow(m) + word], bit);
        if (waits) InterlockedOr(groupAsks[kRoundAsks + word], bit);
    }
    GroupMemoryBarrierWithGroupSync();
    if (at != 0u) return;
    const uint2 wide = tiles();
    const uint tile = group.y * wide.x + group.x, section = (kAskedHead + (kBitsOfLamps + 1u) * wide.x * wide.y + 3u) / 4u * 4u;
    if (all(group.xy == 0u)) {
        for (uint k = 0; k < f->nodes + f->round; ++k) {
            uint* head = g.asked + k * section;
            head[1] = head[2] = head[kAskedOne + 1u] = head[kAskedOne + 2u] = 1u;
        }
        g.report[1] = f->nodes != 0u ? f->room : f->roundRoom;
    }
    for (uint k = 0; k < f->nodes + f->round; ++k) {
        const bool lamps = k < f->nodes;
        const uint bits = lamps ? kBitsOfLamps : kBitsOfRound, from = lamps ? kBitsOfLamps * k : kRoundAsks;
        uint* head = g.asked + k * section;
        uint any = 0u;
        for (uint w = 0; w < bits; ++w) head[kAskedHead + bits * tile + w] = groupAsks[from + w], any |= groupAsks[from + w];
        if (any == 0u) continue;
        InterlockedAdd(g.report[lamps ? 2u : 3u], 1u);
        uint n;
        InterlockedAdd(head[kAskedCount], 1u, n);
        InterlockedAdd(head[kAskedOne], 1u);
        if ((n & 63u) == 0u) InterlockedAdd(head[0], 1u);
        head[kAskedHead + bits * wide.x * wide.y + n] = group.x | group.y << 16;
    }
    if (round) ((uint2*)g.knots)[tile] = uint2(groupApart[0], groupApart[1]);
    if (groupRest != 0u) InterlockedMax(g.report[0], groupRest);
}
