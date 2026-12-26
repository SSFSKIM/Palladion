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
    uint uneven;  // the parts in which the places about it differ in the key itself, where that is looked at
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
    const float even = f->level[6].x;
    float low[13], high[13];
    if (even > 0.0) for (uint k = 0; k < 13u; ++k) { low[k] = 2.0; high[k] = -2.0; }
    for (uint i = 0; i < 4; ++i) {
        const int2 d = int2(i & 1u, i >> 1), q = clamp(int2(base) + d, 0, size - 1);
        const float2 one = select(d == 1, w, 1.0 - w);
        const float weight = max(one.x * one.y, 1e-3);
        const uint2 kk = plane.Load(int3(q, 0));
        if (kk.y >> 28 == 0u || !same(f, key, kk, q, at, flat, side)) continue;
        const uint4 theirs = shares.Load(int3(q, 0)), sky = round.Load(int3(q, 0));
        add(o, theirs, sky, weight);
        if (even > 0.0) {
            const float4 part = float4(floats(sky.x), floats(sky.y));
            for (uint k = 0; k < 13u; ++k) {
                const float value = k < 9u ? float(theirs[k / 3u] >> (10u * (k % 3u)) & 1023u) * (1.0 / 1023.0) : part[k - 9u];
                low[k] = min(low[k], value);
                high[k] = max(high[k], value);
            }
        }
    }
    if (o.weight < .02) return (Arrives)0;
    if (even > 0.0) for (uint k = 0; k < 13u; ++k) if (high[k] - low[k] > even) o.uneven |= 1u << min(k, 9u);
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
// The same by whether the later one has more: those bits stand ten higher.
uint passedBy(Arrives a, Arrives b, float by) {
    uint off = 0u;
    [ForceUnroll] for (uint k = 0; k < 9; ++k) if (abs(a.share[k] - b.share[k]) >= by) off |= 1u << (k + (b.share[k] > a.share[k] ? 10u : 0u));
    const float4 d = b.part - a.part;
    if (max(max(d.x, d.y), max(d.z, d.w)) >= by) off |= 1u << 19;
    if (min(min(d.x, d.y), min(d.z, d.w)) <= -by) off |= 1u << 9;
    return off;
}
static const uint kUnseen = 1u << 10;  // no key shows it
void packed(Arrives a, out uint4 shares, out uint4 round) {
    shares = 0u;
    [ForceUnroll] for (uint k = 0; k < 9; ++k) shares[k / 3u] |= uint(saturate(a.share[k]) * 1023.0 + .5) << (10u * (k % 3u));
    const Opens q = { a.a, a.b };
    round = uint4(packAround(a.part), packOpens(q));
}

// Behind the records, by level two maps of the view's tiles of 8 x 8, a bit a part: where a level's two keys differ (csKeep, then
// csClose's own), and that grown over a reach (csGrow). What lies between places that differ was passed by an edge meanwhile, though
// both keys agree on it: a strip of sun over a thing that runs through it.
uint* tilesOf(uint level, uint which) {
    const uint2 tiles = (uint2(g.f->width, g.f->height) + 7u) / 8u;
    return g.outRest + 8u * g.room + tiles.x * tiles.y * (2u * level + which);
}
uint atTile(uint level, uint which, uint2 tile) { return tilesOf(level, which)[tile.y * ((g.f->width + 7u) / 8u) + tile.x]; }
groupshared uint differ[20];
// Takes the surfaces of pixel `p` from the level's two keys, or leaves it; the parts they differ in by as much as an edge that goes by.
uint keep(int2 p, uint level, uint first, uint second, uint before) {
    Keep* f = g.f;
    const Surfaces v = { g.others, g.k, g.s, g.more };
    const uint count = surfaceCount(v, p);
    bool every = count != 0u;
    uint off = 0u, passed = 0u;
    float rough = level == 0u ? 0.0 : g.kept.Load(p).x;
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
                const uint parts = uint(f->level[7].y);  // that are looked at
                const uint uneven = (a.uneven | b.uneven) & parts;
                if (uneven != 0u) {  // the finished form would ask the key itself more finely there
                    if (level == 0u) rough = .25;
                    off |= uneven;
                    passed |= passedBy(a, b, f->least) & (parts | parts << 10);
                    continue;
                }
                off |= apart(a, b, f->threshold) & parts;
                passed |= passedBy(a, b, f->least) & (parts | parts << 10);
                if (off != 0u) continue;
                [ForceUnroll] for (uint k = 0; k < 9; ++k) a.share[k] = lerp(a.share[k], b.share[k], t);
                a.part = lerp(a.part, b.part, t);
                a.a = lerp(a.a, b.a, t);
                a.b = lerp(a.b, b.b, t);
            } else if (f->level[level].z == 0.0) {
                off |= kUnseen;  // one alone says nothing of how it goes on
                continue;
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
    // Not taken: which parts the last and nearest two differ in, or were passed over there.
    g.kept.Store(p, float4(rough, float(off != 0u ? off : before), 0, every ? 1.0 + float(level) : 0.0));
    return passed;
}
static const uint kBetween = 1u << 11;  // the keys agree, and those about it don't

[shader("compute")]
[numthreads(8, 8, 1)]
void csKeep(uint3 id : SV_DispatchThreadID, uint3 tile : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane < 20u) differ[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    Keep* f = g.f;
    const int2 p = int2(id.xy);
    const uint level = g.which & 255u;
    const bool begins = g.which >> 24 != 0u;
    if (all(id.xy < uint2(f->width, f->height))) {
        const uint taken = begins ? 0u : uint(g.kept.Load(p).a + .5);
        // What the level before took is given back where its tile lies between places that differ.
        const uint between = taken == level && level != 0u && f->level[level - 1u].y > 0.0 ? atTile(level - 1u, 0u, tile.xy) : 0u;
        if (taken == 0u || between != 0u) {
            const uint off = keep(p, level, g.which >> 8 & 255u, g.which >> 16 & 255u, between);
            for (uint k = 0; k < 20u; ++k) if ((off >> k & 1u) != 0u) InterlockedAdd(differ[k], 1u);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0u || f->level[level].y <= 0.0) return;
    uint bits = 0u;
    for (uint k = 0; k < 10u; ++k) if (differ[k] + differ[k + 10u] >= max(f->sharp, 1u)) bits |= (differ[k] != 0u ? 1u << k : 0u) | (differ[k + 10u] != 0u ? 1u << (k + 10u) : 0u);
    tilesOf(level, 0u)[tile.y * ((f->width + 7u) / 8u) + tile.x] = bits;
}
// As csKeep for one level, for the time that it takes: a tile that shows one thing alone is found in the keys at its corners, and its
// pixels then only go the same way and fetch, one texel each as a filtered texture would. What the key shows between the corners is
// not looked at; that is for a verdict made with the keys. Other tiles go by csKeep's way.
groupshared uint low, high, mixed, whose;
float2 inKey(Keep* f, uint key, uint draw, float3 point) {
    float4* m = (float4*)((uint*)f + f->matricesAt) + 3u * (key * (f->draws + 1u) + draw);
    const float4 one = float4(point, 1.0);
    const KeyPlace p = f->key[key];
    const float3 way = float3(dot(m[0], one), dot(m[1], one), dot(m[2], one)) - p.from.xyz;
    return float2(dot(way, p.x.xyz), dot(way, p.y.xyz)) / (p.camera.perspective != 0.0 ? dot(way, p.ahead.xyz) : 1.0);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFast(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    if (lane == 0u) { low = ~0u; high = 0u; mixed = 0u; }
    GroupMemoryBarrierWithGroupSync();
    Keep* f = g.f;
    const int2 p = int2(id.xy);
    const uint first = g.which >> 8 & 255u, second = g.which >> 16 & 255u;
    const bool inside = all(id.xy < uint2(f->width, f->height));
    Surface s = (Surface)0;
    uint count = 0u;
    if (inside) {
        const uint2 kk = g.k.Load(int3(p, 0));
        count = kk.y >> 28;
        if (count == 1u) {
            s = unpackSurface(kk, g.s.Load(int3(p, 0)), kFirstSurface);
            InterlockedMin(low, s.triangle);
            InterlockedMax(high, s.triangle);
        } else if (count > 1u) {
            InterlockedOr(mixed, 1u);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    uint* chunks = (uint*)f + f->chunksAt;
    if (lane == 0u && high != 0u) {  // a draw's chunks follow each other
        const uint a = drawIn(chunks, low), b = drawIn(chunks, high);
        if (a != b) InterlockedOr(mixed, 1u);
        whose = min(a, f->draws);
    }
    GroupMemoryBarrierWithGroupSync();
    float3 at = 0.0;
    if (count == 1u) at = surfacePoint(&f->camera, p, s);
    if (mixed == 0u && count == 1u && f->level[7].z == 0.0 && (lane == 0u || lane == 7u || lane == 56u || lane == 63u)) {
        const Arrives a = readKey(f, first, g.planeA, g.sharesA, g.roundA, whose, at, s.flat), b = readKey(f, second, g.planeB, g.sharesB, g.roundB, whose, at, s.flat);
        if (a.weight < .98 || b.weight < .98) InterlockedOr(mixed, 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (!inside) return;
    if (mixed != 0u) {
        keep(p, 0u, first, second, 0u);
        return;
    }
    if (count == 0u) {
        g.kept.Store(p, 0.0);
        return;
    }
    const int3 qa = int3(int2(inKey(f, first, whose, at)), 0), qb = int3(int2(inKey(f, second, whose, at)), 0);
    const float t = f->level[0].x;
    Arrives o = (Arrives)0;
    add(o, g.sharesA.Load(qa), g.roundA.Load(qa), 1.0 - t);
    add(o, g.sharesB.Load(qb), g.roundB.Load(qb), t);
    uint4 shares, round;
    packed(o, shares, round);
    g.shares.Store(p, shares);
    g.round.Store(p, round);
    g.kept.Store(p, float4(0, 0, 1, 1));  // z: by its tile
}
// The map grown by the level's reach in tiles, a thread each; and shrunk by it again, less `w` that stay: closed.
[shader("compute")]
[numthreads(8, 8, 1)]
void csGrow(uint3 id : SV_DispatchThreadID) {
    const uint level = g.which & 255u;
    const int2 tiles = int2((uint2(g.f->width, g.f->height) + 7u) / 8u), p = int2(id.xy);
    if (any(p >= tiles)) return;
    const int reach = int(g.f->level[level].y);
    uint bits = 0u;
    for (int y = max(p.y - reach, 0); y <= min(p.y + reach, tiles.y - 1); ++y)
        for (int x = max(p.x - reach, 0); x <= min(p.x + reach, tiles.x - 1); ++x) bits |= atTile(level, 0u, uint2(x, y));
    tilesOf(level, 1u)[p.y * tiles.x + p.x] = bits;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csClose(uint3 id : SV_DispatchThreadID) {
    const uint level = g.which & 255u;
    const int2 tiles = int2((uint2(g.f->width, g.f->height) + 7u) / 8u), p = int2(id.xy);
    if (any(p >= tiles)) return;
    const int reach = max(int(g.f->level[level].y) - int(g.f->level[level].w), 0);
    uint bits = 1023u;
    // What goes by leaves one place and comes to another, so both signs lie within its reach; a shadow that only goes on has one.
    const uint own = atTile(level, 0u, uint2(p)), near = atTile(level, 1u, uint2(p));
    for (int y = max(p.y - reach, 0); y <= min(p.y + reach, tiles.y - 1); ++y)
        for (int x = max(p.x - reach, 0); x <= min(p.x + reach, tiles.x - 1); ++x) {
            const uint one = atTile(level, 1u, uint2(x, y));
            bits &= one | one >> 10;
        }
    if (g.f->level[7].w != 0.0) bits &= near & near >> 10;
    tilesOf(level, 0u)[p.y * tiles.x + p.x] = (bits | own | own >> 10) & 1023u;
}
// After the last level: what it took is given back where its tile lies between places that differ, and is the frame's own.
[shader("compute")]
[numthreads(8, 8, 1)]
void csSettle(uint3 id : SV_DispatchThreadID, uint3 tile : SV_GroupID) {
    const uint level = g.which & 255u;
    if (any(id.xy >= uint2(g.f->width, g.f->height)) || g.f->level[level].y <= 0.0) return;
    const float4 o = g.kept.Load(int2(id.xy));
    const uint bits = uint(o.a + .5) == level + 1u ? atTile(level, 0u, tile.xy) : 0u;
    if (bits != 0u) g.kept.Store(int2(id.xy), float4(o.x, float(bits | kBetween), 0, 0));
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
    uint reach;           // how many tiles about it a witness speaks for; over 8 bits how many must speak against it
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
    const int around = int(d.reach & 255u), across = 2 * (2 * around + 1);
    if (d.threshold > 0.0)
        for (int n = int(lane); n < across * across; n += 64) {
            const int2 cell = int2(tile.xy) * 2 - 2 * around + int2(n % across, n / across);
            const uint h = (uint(cell.x) * 0x9e3779b1u ^ uint(cell.y) * 0x85ebca77u ^ d.turn * 0xc2b2ae3du) >> 13;
            if (witness(cell * 4 + int2(h & 3u, h >> 2 & 3u)) > d.threshold) InterlockedAdd(failed, 1u);
        }
    GroupMemoryBarrierWithGroupSync();
    if (any(id.xy >= uint2(d.width, d.height))) return;
    float4 o = d.kept.Load(int3(int2(id.xy), 0));
    if (failed >= max(d.reach >> 8, 1u) && o.a > 0.0) o = float4(1.0, 0.0, 0.0, 0.0);  // x: by its witnesses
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

// Three marks at one place in sixteen that a level's two keys agree on, against the truth of the frame, by part, and apart for things at
// rest and things that go: its light is another now (the frame's own light by many rays), the closing's, and that something which moves
// stands in the way to the light at one of the frames between the two keys (csProve). Counted alone; the picture is the frame's own.
struct ProveLamp { float4 at; uint kind, moves, pad0, pad1; };  // kind 1: a panel, its middle and the radius about it; 0: a sun, where it is and its tangent
struct ProveBox { float4 row[3]; float4 half; };
struct Prove {
    SurfaceCamera camera;
    uint width, height, draws, chunksAt;
    uint movesAt, boxesAt, boxes, casting;   // in words from here: whether a draw moves between the keys, a word each
    ProveLamp lamp[9];
};
struct ProvePush {
    Prove* f;
    uint* words;      // 2 x 10 x 8
    uint* rest;       // of the light kept: the maps lie behind its records
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<float4>> kept;
    DescriptorHandle<Texture2D<uint4>> shares;
    DescriptorHandle<Texture2D<uint4>> round;
    DescriptorHandle<Texture2D<uint>> own0;
    DescriptorHandle<Texture2D<uint>> own1;
    DescriptorHandle<Texture2D<uint>> own2;
    DescriptorHandle<Texture2D<float4>> part;
    uint room, nodes, hasRound;
    float by;
};
[[vk::push_constant]] ConstantBuffer<ProvePush> v;
[shader("compute")]
[numthreads(4, 4, 1)]
void csProve(uint3 id : SV_DispatchThreadID) {
    Prove* f = v.f;
    const int2 p = int2(id.xy) * 4 + int2(1, 2);
    if (any(p >= int2(f->width, f->height)) || v.kept.Load(int3(p, 0)).a == 0.0) return;
    const uint2 kk = v.k.Load(int3(p, 0));
    if (kk.y >> 28 != 1u) return;
    const Surface s = unpackSurface(kk, v.s.Load(int3(p, 0)), kFirstSurface);
    if (!s.lit) return;
    const float3 at = surfacePoint(&f->camera, p, s);
    const uint draw = min(drawIn((uint*)f + f->chunksAt, s.triangle), f->draws);
    const bool goes = draw >= f->draws || ((uint*)f)[f->movesAt + draw] != 0u;
    const uint4 shares = v.shares.Load(int3(p, 0)), round = v.round.Load(int3(p, 0));
    uint truth = 0u;
    for (uint k = 0; k < f->casting; ++k) {
        const uint own = k < 3u ? v.own0.Load(int3(p, 0)) : k < 6u ? v.own1.Load(int3(p, 0)) : v.own2.Load(int3(p, 0));
        if (abs(float(own >> 10u * (k % 3u) & 1023u) - float(shares[k / 3u] >> 10u * (k % 3u) & 1023u)) > 1023.0 * v.by) truth |= 1u << k;
    }
    if (v.hasRound != 0u) {
        const float4 a = abs(v.part.Load(int3(p, 0)) - float4(floats(round.x), floats(round.y)));
        if (max(max(a.x, a.y), max(a.z, a.w)) > v.by) truth |= 1u << 9;
    }
    const uint2 tile = uint2(p) / 8u;
    const uint closed = v.rest[8u * v.room + tile.y * ((f->width + 7u) / 8u) + tile.x];
    uint passed = 0u;
    for (uint k = 0; k < f->casting; ++k) if (f->lamp[k].moves != 0u) passed |= 1u << k;
    ProveBox* boxes = (ProveBox*)((uint*)f + f->boxesAt);
    for (uint b = 0; b < f->boxes; ++b) {
        const ProveBox box = boxes[b];
        const float4 one = float4(at, 1.0);
        const float3 q = float3(dot(box.row[0], one), dot(box.row[1], one), dot(box.row[2], one));  // the place in the box's own axes
        const float size = length(box.half.xyz), far = length(q);
        for (uint k = 0; k < f->casting; ++k) {
            if ((passed >> k & 1u) != 0u) continue;
            const ProveLamp lamp = f->lamp[k];
            const float3 way = lamp.kind != 0u ? lamp.at.xyz - at : lamp.at.xyz;
            const float3 d = float3(dot(box.row[0].xyz, way), dot(box.row[1].xyz, way), dot(box.row[2].xyz, way));
            const float most = lamp.kind != 0u ? 1.0 : 1e9, long = dot(d, d);
            const float t = clamp((-dot(q, d) / sqrt(long) + size) / sqrt(long), 0.0, most);  // the box ends there at the latest
            const float3 h = box.half.xyz + lamp.at.w * t;
            const float3 slope = 1.0 / select(abs(d) < 1e-12, 1e-12, d), a = (-h - q) * slope, c = (h - q) * slope;
            const float3 low = min(a, c), high = max(a, c);
            if (max(max(low.x, low.y), max(low.z, 0.0)) <= min(min(high.x, high.y), min(high.z, most))) passed |= 1u << k;
        }
        if (v.hasRound != 0u && (passed >> 9 & 1u) == 0u) {
            // How much of the half sphere it hides, by cosine: its outline over the square of how far it is.
            const float3 n = float3(dot(box.row[0].xyz, s.flat), dot(box.row[1].xyz, s.flat), dot(box.row[2].xyz, s.flat));
            const float3 to = -q / max(far, 1e-6), h = box.half.xyz;
            const float outline = 4.0 * (abs(to.x) * h.y * h.z + abs(to.y) * h.x * h.z + abs(to.z) * h.x * h.y);
            const float top = dot(n, -q) + dot(abs(n), h);  // how high above the surface it reaches
            if (top > 0.0 && (far < 1.5 * size || outline * max(saturate(dot(n, to)), top / max(far, 1e-6) * .5) > .012 * 3.14159 * far * far)) passed |= 1u << 9;
        }
    }
    for (uint k = 0; k < 10u; ++k) {
        if (k < 9u ? k >= f->casting : v.hasRound == 0u) continue;
        const uint which = (truth >> k & 1u) | (closed >> k & 1u) << 1 | (passed >> k & 1u) << 2;
        InterlockedAdd(v.words[(goes ? 80u : 0u) + 8u * k + which], 1u);
    }
}

// Of the places that the frame has to ask: whether every second one in each direction would do, by the frame's own light at all of them.
struct CoarsePush {
    uint* words;      // 10 x 4
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<float4>> kept;
    DescriptorHandle<Texture2D<uint>> own0;
    DescriptorHandle<Texture2D<uint>> own1;
    DescriptorHandle<Texture2D<uint>> own2;
    DescriptorHandle<Texture2D<float4>> part;
    uint width, height, casting, hasRound;
    float by;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<CoarsePush> w;
float4 ownAt(int2 p, uint part) {
    if (part == 9u) return w.part.Load(int3(p, 0));
    const uint own = part < 3u ? w.own0.Load(int3(p, 0)) : part < 6u ? w.own1.Load(int3(p, 0)) : w.own2.Load(int3(p, 0));
    return float(own >> 10u * (part % 3u) & 1023u) / 1023.0;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csCoarse(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy), size = int2(w.width, w.height);
    if (any(p >= size)) return;
    const uint2 kk = w.k.Load(int3(p, 0));
    const float4 kept = w.kept.Load(int3(p, 0));
    if (kk.y >> 28 == 0u || kept.a > 0.0) return;
    const uint off = uint(kept.y + .5);
    const int2 first = p & ~1;
    const float2 t = float2(p - first) * .5;
    bool alike = kk.y >> 28 == 1u;
    for (uint i = 0; i < 4; ++i) {
        const uint2 there = w.k.Load(int3(min(first + int2(i & 1u, i >> 1) * 2, size - 1), 0));
        if (there.y >> 28 != 1u || abs(asfloat(there.x) - asfloat(kk.x)) > .02 * abs(asfloat(kk.x)) || dot(fromOctahedral(there.y & 0xfffffffu, 14), fromOctahedral(kk.y & 0xfffffffu, 14)) < .9) alike = false;
    }
    for (uint k = 0; k < 10u; ++k) {
        if (k < 9u ? k >= w.casting : w.hasRound == 0u) continue;
        if ((off >> k & 1u) == 0u && (off & kUnseen) == 0u) continue;
        InterlockedAdd(w.words[4u * k], 1u);
        if (!alike) continue;
        InterlockedAdd(w.words[4u * k + 1u], 1u);
        float4 low = 2.0, high = -2.0, sum = 0.0;
        for (uint i = 0; i < 4; ++i) {
            const int2 d = int2(i & 1u, i >> 1);
            const float4 v4 = ownAt(min(first + d * 2, size - 1), k);
            const float2 one = select(d == 1, t, 1.0 - t);
            low = min(low, v4);
            high = max(high, v4);
            sum += one.x * one.y * v4;
        }
        if (any(high - low > w.by)) continue;
        InterlockedAdd(w.words[4u * k + 2u], 1u);
        if (any(abs(sum - ownAt(p, k)) > w.by)) InterlockedAdd(w.words[4u * k + 3u], 1u);
    }
}
