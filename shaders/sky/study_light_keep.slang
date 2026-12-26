//! targets spirv
// Study 16, form A, a trial: how much of each lamp and of the light from all round arrives at a view's surfaces, read from the
// same film's light at stated frames (keys). A key's content is what today's passes say of a surface: its lamps' shares, the sky's
// parts and where it is open; so shading, materials and glass read what they always do. Each surface is found in a key by the
// pose that its thing has there (csKeep). Witnesses, one place in 4 x 4 asked in the frame itself, are held against what was
// read (csDecide), and what is left is the frame's own (csShares, csRound).
#include "../view3d/surfaces.slang"
#include "parts.slang"
#include "study_keys.slang"

struct Push {
    Keep* f;
    uint4* others;
    uint* outRest;    // eight words a record: the shares of three products, a pad, part, opens
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<uint2>> planeA;
    DescriptorHandle<Texture2D<uint4>> sharesA;
    DescriptorHandle<Texture2D<uint4>> roundA;
    DescriptorHandle<Texture2D<uint2>> planeB;
    DescriptorHandle<Texture2D<uint4>> sharesB;
    DescriptorHandle<Texture2D<uint4>> roundB;
    DescriptorHandle<RWTexture2D<float4>> kept;
    DescriptorHandle<RWTexture2D<uint4>> shares;
    DescriptorHandle<RWTexture2D<uint4>> round;
    uint which, room;     // level, a, b, first: a byte each
};
[[vk::push_constant]] ConstantBuffer<Push> g;

struct Arrives {
    float share[9];
    float4 part, a, b;
    float weight;
};
void add(inout Arrives o, uint4 shares, uint4 round, float weight) {
    [ForceUnroll] for (uint k = 0; k < 9; ++k) o.share[k] += weight * float(shares[k / 3u] >> (10u * (k % 3u)) & 1023u) * (1.0 / 1023.0);
    o.part += weight * float4(floats(round.x), floats(round.y));
    const Opens q = opensOf(round.zw);
    o.a += weight * q.a;
    o.b += weight * q.b;
    o.weight += weight;
}
Arrives readKey(Keep* f, uint key, DescriptorHandle<Texture2D<uint2>> plane, DescriptorHandle<Texture2D<uint4>> shares, DescriptorHandle<Texture2D<uint4>> round, uint draw, float3 point, float3 normal) {
    Arrives o = (Arrives)0;
    float3 at, flat;
    float2 px;
    float side;
    if (!placed(f, key, draw, point, normal, at, flat, px, side)) return o;
    const int2 size = int2(f->key[key].camera.width, f->key[key].camera.height);
    const float2 t = px - .5, base = floor(t), w = t - base;
    for (uint i = 0; i < 4; ++i) {
        const int2 d = int2(i & 1u, i >> 1), q = clamp(int2(base) + d, 0, size - 1);
        const float2 one = select(d == 1, w, 1.0 - w);
        const float weight = max(one.x * one.y, 1e-3);
        const uint2 kk = plane.Load(int3(q, 0));
        if (kk.y >> 28 == 0u || !same(f, key, kk, q, at, flat, side)) continue;
        add(o, shares.Load(int3(q, 0)), round.Load(int3(q, 0)), weight);
    }
    if (o.weight < .02) return (Arrives)0;
    const float by = 1.0 / o.weight;
    [ForceUnroll] for (uint k = 0; k < 9; ++k) o.share[k] *= by;
    o.part *= by;
    o.a *= by;
    o.b *= by;
    return o;
}
// Which parts the two differ in by as much as `by`: a bit a lamp, then one for the light from all round.
uint apart(Arrives a, Arrives b, float by) {
    uint off = 0u;
    [ForceUnroll] for (uint k = 0; k < 9; ++k) if (!(abs(a.share[k] - b.share[k]) < by)) off |= 1u << k;
    const float4 d = abs(a.part - b.part);
    return !(max(max(d.x, d.y), max(d.z, d.w)) < by) ? off | 1u << 9 : off;
}
static const uint kUnseen = 1u << 10;  // no key shows it
void packed(Arrives a, out uint4 shares, out uint4 round) {
    shares = 0u;
    [ForceUnroll] for (uint k = 0; k < 9; ++k) shares[k / 3u] |= uint(saturate(a.share[k]) * 1023.0 + .5) << (10u * (k % 3u));
    const Opens q = { a.a, a.b };
    round = uint4(packAround(a.part), packOpens(q));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csKeep(uint3 id : SV_DispatchThreadID) {
    Keep* f = g.f;
    const int2 p = int2(id.xy);
    if (any(id.xy >= uint2(f->width, f->height))) return;
    const uint level = g.which & 255u, first = g.which >> 8 & 255u, second = g.which >> 16 & 255u;
    const bool begins = g.which >> 24 != 0u;
    if (!begins && g.kept.Load(p).a > 0.0) return;
    const Surfaces v = { g.others, g.k, g.s, g.more };
    const uint count = surfaceCount(v, p);
    bool every = count != 0u;
    uint off = 0u;
    for (uint n = 0; n < count; ++n) {
        const Surface s = surfaceAt(v, p, n);
        if (!s.lit) continue;
        const float3 at = surfacePoint(&f->camera, p, s);
        const uint draw = min(drawIn((uint*)f + f->chunksAt, s.triangle), f->draws);
        Arrives a = readKey(f, first, g.planeA, g.sharesA, g.roundA, draw, at, s.flat);
        if (first != second) {
            const Arrives b = readKey(f, second, g.planeB, g.sharesB, g.roundB, draw, at, s.flat);
            if (a.weight > 0.0 && b.weight > 0.0) {
                const float t = f->level[level].x;
                off |= apart(a, b, f->threshold);
                if (off != 0u) continue;
                [ForceUnroll] for (uint k = 0; k < 9; ++k) a.share[k] = lerp(a.share[k], b.share[k], t);
                a.part = lerp(a.part, b.part, t);
                a.a = lerp(a.a, b.a, t);
                a.b = lerp(a.b, b.b, t);
            } else if (b.weight > 0.0) {
                a = b;
            }
        }
        if (!(a.weight > 0.0)) {
            off |= kUnseen;
            continue;
        }
        uint4 shares, round;
        packed(a, shares, round);
        if (n == 0u) {
            g.shares.Store(p, shares);
            g.round.Store(p, round);
        } else if (s.index < g.room) {
            uint* r = g.outRest + 8u * s.index;
            r[0] = shares.x; r[1] = shares.y; r[2] = shares.z;
            r[4] = round.x; r[5] = round.y; r[6] = round.z; r[7] = round.w;
        } else {
            every = false;
        }
    }
    every = every && off == 0u;
    // Not taken: which parts the last and nearest two differ in.
    g.kept.Store(p, float4(0, float(off), 0, every ? 1.0 + float(level) : 0.0));
}

// The frame's own light at one place in 4 x 4, against what was read there. A tile whose witnesses speak against it is the frame's own.
struct DecidePush {
    DescriptorHandle<Texture2D<float4>> kept;
    DescriptorHandle<Texture2D<uint4>> shares;
    DescriptorHandle<Texture2D<uint4>> round;
    DescriptorHandle<Texture2D<uint>> own0;
    DescriptorHandle<Texture2D<uint>> own1;
    DescriptorHandle<Texture2D<uint>> own2;
    DescriptorHandle<Texture2D<float4>> part;
    DescriptorHandle<RWTexture2D<float4>> outKept;
    uint width, height, nodes, hasRound;
    float threshold;      // of one witness; 0: none is asked
    uint reach;           // how many tiles about it a witness speaks for
    uint turn;            // which of the sixteen places are asked: the frame's
    uint pattern;         // 0, or what is asked whatever the keys say, to learn its price: 1 nothing, 2 everything, 3 | n << 8 one tile in n, 4 | n << 8 one pixel in n
};
[[vk::push_constant]] ConstantBuffer<DecidePush> d;
groupshared uint failed;
float witness(int2 p) {  // how far apart the two are there; 0 where nothing was read
    if (any(p < 0) || any(p >= int2(d.width, d.height)) || d.kept.Load(int3(p, 0)).a == 0.0) return 0.0;
    const uint4 shares = d.shares.Load(int3(p, 0)), round = d.round.Load(int3(p, 0));
    uint3 own = 0u;
    if (d.nodes > 0u) own.x = d.own0.Load(int3(p, 0));
    if (d.nodes > 1u) own.y = d.own1.Load(int3(p, 0));
    if (d.nodes > 2u) own.z = d.own2.Load(int3(p, 0));
    float off = 0.0;
    for (uint n = 0; n < d.nodes; ++n)
        [ForceUnroll] for (uint k = 0; k < 3; ++k) off = max(off, abs(float(own[n] >> 10u * k & 1023u) - float(shares[n] >> 10u * k & 1023u)) / 1023.0);
    if (d.hasRound != 0u) {
        const float4 a = abs(d.part.Load(int3(p, 0)) - float4(floats(round.x), floats(round.y)));
        off = max(off, max(max(a.x, a.y), max(a.z, a.w)));
    }
    return off;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csDecide(uint3 id : SV_DispatchThreadID, uint3 tile : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane == 0u) failed = 0u;
    GroupMemoryBarrierWithGroupSync();
    // The witnesses of this tile and of those within `reach`: a thread each.
    const int across = int(2u * (2u * d.reach + 1u));
    if (d.threshold > 0.0)
        for (int n = int(lane); n < across * across; n += 64) {
            const int2 cell = int2(tile.xy) * 2 - int(2u * d.reach) + int2(n % across, n / across);
            const uint h = (uint(cell.x) * 0x9e3779b1u ^ uint(cell.y) * 0x85ebca77u ^ d.turn * 0xc2b2ae3du) >> 13;
            if (witness(cell * 4 + int2(h & 3u, h >> 2 & 3u)) > d.threshold) InterlockedOr(failed, 1u);
        }
    GroupMemoryBarrierWithGroupSync();
    if (any(id.xy >= uint2(d.width, d.height))) return;
    float4 o = d.kept.Load(int3(int2(id.xy), 0));
    if (failed != 0u && o.a > 0.0) o = float4(1.0, 0.0, 0.0, 0.0);  // x: by its witnesses
    if (d.pattern != 0u) {
        const uint kind = d.pattern & 255u;
        const uint2 of = kind == 3u ? id.xy / 8u : id.xy;
        uint h = of.x * 0x9e3779b1u ^ of.y * 0x85ebca77u;
        h = (h ^ h >> 15) * 0x2c1b3c6du;
        h ^= h >> 13;
        const bool fresh = kind == 2u || (kind > 2u && h % (d.pattern >> 8) == 0u);
        o = float4(0.0, 0.0, 0.0, fresh ? 0.0 : 1.0);
    }
    d.outKept.Store(int2(id.xy), o);
}

struct SharesPush {
    uint* rest;       // the frame's own
    uint* keptRest;
    uint* outRest;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> kept;
    DescriptorHandle<Texture2D<uint4>> shares;
    DescriptorHandle<Texture2D<uint>> own;
    DescriptorHandle<RWTexture2D<uint>> outShares;
    uint width, height, room, which;
};
[[vk::push_constant]] ConstantBuffer<SharesPush> h;
[shader("compute")]
[numthreads(8, 8, 1)]
void csShares(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
    if (any(id.xy >= uint2(h.width, h.height))) return;
    const uint count = h.k.Load(int3(p, 0)).y >> 28;
    if (count == 0u) {
        h.outShares.Store(p, 0u);
        return;
    }
    const bool kept = h.kept.Load(int3(p, 0)).a > 0.0;
    h.outShares.Store(p, kept ? h.shares.Load(int3(p, 0))[h.which] : h.own.Load(int3(p, 0)));
    if (count < 2u) return;
    const uint more = h.more.Load(int3(p, 0));
    for (uint i = more; i + 1u < more + count && i < h.room; ++i) h.outRest[i] = kept ? h.keptRest[8u * i + h.which] : h.rest[i];
}

struct RoundPush {
    uint4* rest;
    uint* keptRest;
    uint4* outRest;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> kept;
    DescriptorHandle<Texture2D<uint4>> round;
    DescriptorHandle<Texture2D<float4>> part;
    DescriptorHandle<Texture2D<float4>> a;
    DescriptorHandle<Texture2D<float4>> b;
    DescriptorHandle<RWTexture2D<float4>> outPart;
    DescriptorHandle<RWTexture2D<float4>> outA;
    DescriptorHandle<RWTexture2D<float4>> outB;
    uint width, height, room, pad;
};
[[vk::push_constant]] ConstantBuffer<RoundPush> r;
[shader("compute")]
[numthreads(8, 8, 1)]
void csRound(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
    if (any(id.xy >= uint2(r.width, r.height))) return;
    const uint count = r.k.Load(int3(p, 0)).y >> 28;
    if (count == 0u) return;
    const bool kept = r.kept.Load(int3(p, 0)).a > 0.0;
    if (kept) {
        const uint4 w = r.round.Load(int3(p, 0));
        const Opens q = opensOf(w.zw);
        r.outPart.Store(p, float4(floats(w.x), floats(w.y)));
        r.outA.Store(p, q.a);
        r.outB.Store(p, q.b);
    } else {
        r.outPart.Store(p, r.part.Load(int3(p, 0)));
        r.outA.Store(p, r.a.Load(int3(p, 0)));
        r.outB.Store(p, r.b.Load(int3(p, 0)));
    }
    if (count < 2u) return;
    const uint more = r.more.Load(int3(p, 0));
    for (uint i = more; i + 1u < more + count && i < r.room; ++i)
        r.outRest[i] = kept ? uint4(r.keptRest[8u * i + 4u], r.keptRest[8u * i + 5u], r.keptRest[8u * i + 6u], r.keptRest[8u * i + 7u]) : r.rest[i];
}

// A key from the frame that made it to those that read it: twelve words a pixel.
struct CarryPush {
    uint* bytes;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint>> own0;
    DescriptorHandle<Texture2D<uint>> own1;
    DescriptorHandle<Texture2D<uint>> own2;
    DescriptorHandle<Texture2D<float4>> part;
    DescriptorHandle<Texture2D<float4>> a;
    DescriptorHandle<Texture2D<float4>> b;
    DescriptorHandle<RWTexture2D<uint2>> plane;
    DescriptorHandle<RWTexture2D<uint4>> shares;
    DescriptorHandle<RWTexture2D<uint4>> round;
    uint width, height, nodes, hasRound;
};
[[vk::push_constant]] ConstantBuffer<CarryPush> c;
[shader("compute")]
[numthreads(8, 8, 1)]
void csTake(uint3 id : SV_DispatchThreadID) {
    const int3 p = int3(int2(id.xy), 0);
    if (any(id.xy >= uint2(c.width, c.height))) return;
    uint* w = c.bytes + 12u * (id.y * c.width + id.x);
    const uint2 k = c.k.Load(p);
    w[0] = k.x;
    w[1] = k.y;
    w[2] = c.nodes > 0u ? c.own0.Load(p) : ~0u;
    w[3] = c.nodes > 1u ? c.own1.Load(p) : ~0u;
    w[4] = c.nodes > 2u ? c.own2.Load(p) : ~0u;
    w[5] = 0u;
    uint4 round = 0u;
    if (c.hasRound != 0u) {
        const Opens q = { c.a.Load(p), c.b.Load(p) };
        round = uint4(packAround(c.part.Load(p)), packOpens(q));
    }
    w[6] = round.x; w[7] = round.y; w[8] = round.z; w[9] = round.w;
    w[10] = 0u; w[11] = 0u;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csStore(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
    if (any(id.xy >= uint2(c.width, c.height))) return;
    uint* w = c.bytes + 12u * (id.y * c.width + id.x);
    c.plane.Store(p, uint2(w[0], w[1]));
    c.shares.Store(p, uint4(w[2], w[3], w[4], 0u));
    c.round.Store(p, uint4(w[6], w[7], w[8], w[9]));
}
