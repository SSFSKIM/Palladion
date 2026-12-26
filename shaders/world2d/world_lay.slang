// What engine.world2d and engine.world2d.planes have in common; their modules, world2d.slang and world2d_planes.slang, say
// before they include it whether planes are among the layers (kHasPlanes). It lays a frame's layers down as light, from the
// front, up to where nothing behind shows, and the background behind them (C4;
// docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md, "The graph").
//
// `find` first asks the layers' own tiles what each layer is under each tile of the frame, so that `lay` goes through those
// alone that show there, and ends at one that hides the rest.
#include "world_read.slang"

struct World {
    uint* table;
    uint64_t* products;
    uint* seen;       // by tile, a word for each eight layers
    uint width;
    uint height;
    uint layers;
    uint reads;       // products: the kept parts, then
    uint copies;      // the lens copies, then those drawn for the frame
    uint begin;       // the first tile
    uint count;       // and how many
    uint columns;     // groups in a row of the dispatch
    uint exact;       // tests: layExact's instants
    uint alone;       // and each layer's mean by itself
    float4 background;  // light
    uint planes;      // products: at last the planes' pictures
    uint planesAt;    // their records, in the table
    uint64_t cells;     // the handles of the lens copies' textures; Metal has no pointer to them in a pushed block
    DescriptorHandle<RWTexture2D<float4>> picture;
    DescriptorHandle<SamplerState> smooth;
};
[[vk::push_constant]] ConstantBuffer<World> g;

static const uint kTile = 16u;
uint across() { return (g.width + kTile - 1u) / kTile; }
uint wordsEach() { return (g.layers + 7u) / 8u; }

#include "world_shutter.slang"
// How many cells of the finest of its copies a way crosses.
float cellsOn(uint4* L, float way) {
    float most = 0.0f;  // cells to a pixel, squared
    for (uint c = 0u; c < 2u; ++c)
        if ((L[WORLD_FLAGS / 4].x & (uint(WORLD_IS_COPY) << c)) != 0u) {
            const float4 turn = asfloat(L[(WORLD_COPY + COPY_WORDS * c + COPY_TURN) / 4]);
            most = max(most, 0.5f * dot(turn, turn));
        }
    return way * sqrt(most);
}

// ---- What shows under a tile --------------------------------------------------------------------------------------

struct Look {
    bool shows, fine, hides;
};
// The tiles of a picture under a box of its cells. `side`: of a part, tiles.
void lookAt(inout Look look, uint partsAt, uint2 parts, uint first, uint side, float2 low, float2 high) {
    const int2 a = int2(floor(low * (1.0f / 16.0f))), b = int2(floor(high * (1.0f / 16.0f)));
    // Past its parts there is nothing.
    const int2 from = max(a, int2(0)), to = min(b, int2(parts * side) - 1), many = to - from + 1;
    if (any(from != a) || any(to != b)) look.hides = false;
    if (any(many <= 0)) return;
    if (many.x * many.y > 144) {  // a long way across: read it
        look.shows = look.fine = true, look.hides = false;
        return;
    }
    for (int y = from.y; y <= to.y; ++y)
        for (int x = from.x; x <= to.x; ++x) {
            uint* at = tileWord(partsAt, parts, first, int2(x, y), side);
            const uint word = at == nullptr ? 0u : *at;
            // A kept picture's kinds are numbers, a copy's word is as this shader's own.
            const bool kept = side == uint(LAYER_PART), shows = kept ? (word & 7u) != LAYER_EMPTY : (word & SEEN_SHOWS) != 0u;
            look.shows = look.shows || shows;
            look.fine = look.fine || (kept ? (word & 7u) == LAYER_FULL : (word & SEEN_FINE) != 0u);
            look.hides = look.hides && shows && (word & 8u) != 0u;
        }
}
void lookOwn(inout Look look, uint4* L, float2 low, float2 high) {
    const uint4 own = L[WORLD_OWN / 4];
    const int2 corner = int2(own.yz), size = int2(int(own.w), int(L[WORLD_OWN / 4 + 1].x));
    const int2 from = int2(floor(low)) - corner, to = int2(ceil(high)) - corner;
    if (any(from < 0) || any(to >= size)) look.hides = false;
    const int2 a = clamp(from, int2(0), size - 1) >> 4, b = clamp(to, int2(0), size - 1) >> 4;
    if (any(to < 0) || any(from >= size)) return;
    uint4* tiles = (uint4*)g.products[g.reads + g.copies + 1u] + own.x;
    const uint wide = (own.w + 15u) / 16u;
    if ((b.x - a.x + 1) * (b.y - a.y + 1) > 144) {
        look.shows = look.fine = true, look.hides = false;
        return;
    }
    uint4 same = uint4(0u);
    for (int y = a.y; y <= b.y; ++y)
        for (int x = a.x; x <= b.x; ++x) {
            const uint4 word = tiles[uint(y) * wide + uint(x)];
            const bool stored = word.x >= OVERLAY_OPAQUE, empty = !stored && all(word.xy == 0u);
            if (x == a.x && y == a.y) same = word;
            look.shows = look.shows || !empty;
            look.fine = look.fine || stored || any(word.xy != same.xy);
            look.hides = look.hides && (stored ? word.x == OVERLAY_OPAQUE : (word.y >> 16) == 0x3C00u);
        }
}
uint found(uint k, uint2 tile) {
    uint4* L = (uint4*)g.table + WORLD_LAYER_WORDS / 4 * k;
    const uint4 head = L[WORLD_FLAGS / 4];
    const uint flags = head.x;
    if (kHasPlanes && (flags & WORLD_IS_LEANING) != 0u) {
        const uint is = lookPlane(head.y, tile).is;
        return (flags & (WORLD_IS_PLUS | WORLD_IS_MULTIPLY)) == 0u && asfloat(head.z) == 1.0f ? is : is & ~SEEN_HIDES;
    }
    const float2 a = float2(kTile * tile), b = min(a + float(kTile) - 1.0f, float2(float(g.width), float(g.height)) - 1.0f);
    float2 low = a, high = b;  // of the frame's pixels, where the middle of the shutter shows it
    if ((flags & WORLD_IS_SMEARED) != 0u)
        for (uint i = 0u; i < 4u; ++i) {
            const float2 q = float2((i & 1u) != 0u ? b.x : a.x, (i & 2u) != 0u ? b.y : a.y);
            // The parabola goes past the farthest of its three places by an eighth of both ways at most.
            const float2 back = gain(L, 0u, q), on = gain(L, 1u, q), past = 0.125f * (abs(back) + abs(on));
            low = min(low, q + min(min(back, on), 0.0f) - past), high = max(high, q + max(max(back, on), 0.0f) + past);
        }
    Look look = {false, false, true};
    if ((flags & WORLD_IS_SHARP) != 0u) {
        if ((flags & WORLD_IS_OWN) != 0u) lookOwn(look, L, low, high);
        else {
            const float4 turn = asfloat(L[0]);
            const float2 from = asfloat(L[LAYER_FROM / 4]).xy, x0 = turn.xy * low.x, x1 = turn.xy * high.x, y0 = turn.zw * low.y, y1 = turn.zw * high.y;
            lookAt(look, head.y, L[LAYER_ACROSS / 4].xy, 0u, uint(LAYER_PART), min(x0, x1) + min(y0, y1) + from, max(x0, x1) + max(y0, y1) + from);
        }
    }
    for (uint c = 0u; c < 2u; ++c) {
        if ((flags & (uint(WORLD_IS_COPY) << c)) == 0u) continue;
        uint4* C = L + (WORLD_COPY + COPY_WORDS * c) / 4;
        const float4 turn = asfloat(C[0]);
        const float2 from = asfloat(C[1].xy), x0 = turn.xy * low.x, x1 = turn.xy * high.x, y0 = turn.zw * low.y, y1 = turn.zw * high.y;
        lookAt(look, C[2].x, C[1].zw, g.reads, uint(COPY_PART), min(x0, x1) + min(y0, y1) + from, max(x0, x1) + max(y0, y1) + from);
    }
    if (!look.shows) return 0u;
    const bool over = (flags & (WORLD_IS_PLUS | WORLD_IS_MULTIPLY)) == 0u && asfloat(head.z) == 1.0f;
    const float2 middle = float2(kTile * tile) + 7.5f;
    const bool far = (flags & WORLD_IS_SMEARED) != 0u && pathIn(L, middle, asfloat(L[WORLD_SHARE / 4].y)) > kAlone;
    return SEEN_SHOWS | (far ? SEEN_FAR : 0u) | (look.fine ? SEEN_FINE : 0u) | (look.hides && over ? SEEN_HIDES : 0u);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void find(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint each = wordsEach(), at = 64u * (group.y * g.columns + group.x) + lane;
    if (at >= g.count * each) return;
    const uint tile = g.begin + at / each, w = at % each;
    const uint2 xy = uint2(tile % across(), tile / across());
    uint word = 0u;
    for (uint k = 8u * w; k < min(8u * w + 8u, g.layers); ++k) word |= found(k, xy) << (4u * (k % 8u));
    g.seen[tile * each + w] = word;
}

// The planes' words are behind the layers', one for each in every tile.
uint* planeWords(uint tile) { return g.seen + (across() * ((g.height + kTile - 1u) / kTile)) * wordsEach() + tile * g.planes; }
// ---- Laying down --------------------------------------------------------------------------------------------------

// What moves hides at an instant what it hides then, so averaging each layer over the shutter by itself would let the
// background through where one ends and the next begins. Hence:
//  * neighbours that move alike, as those at one distance do, are laid on one another at every read, and are one from there;
//  * in a tile with two that move otherwise the shutter is so many parts. In each the layers lie on one another, by their
//    means over it, and then the parts are averaged. One that moves alone, over what stands still, needs no parts.
static const uint kParts = 16u;
// What a pixel's layers so far let through in each part, 16 bits of it, two parts to a word. It lies here because a card has
// no registers for sixteen numbers that are found by an index: they would halve how many tiles it works on at once.
groupshared uint sPart[256u * kParts / 2u];

struct Laid {
    float3 light;
    float3 left;         // what the layers so far let through, but for the parts' shares;
    bool even;           // which are one as long as all let through the same,
    float mean;          // and their mean
    float3 veil;         // and what the planes that wait for their figures leave of the light that is laid now
    uint lane;           // whose parts in sPart
    __init(uint lane_) {
        light = float3(0.0f), left = float3(1.0f), even = true, mean = 1.0f, veil = float3(1.0f), lane = lane_;
    }
    // A layer that is the same over the shutter, or its mean where that does as well.
    [mutating] void lay(float4 v, bool multiplies) {
        if (!multiplies) light += (mean * left * veil) * v.xyz;
        left *= multiplies ? v.xyz + (1.0f - v.w) : float3(1.0f - v.w);
    }
    [mutating] void open() {
        if (even)
            for (uint i = 0u; i < kParts / 2u; ++i) sPart[256u * i + lane] = ~0u;
        even = false, mean = 0.0f;
    }
    // One read of a layer, for `many` parts from `from` on. The factors of one that multiplies are a colour for all parts and
    // a grey for each. `most`: what the layer multiplies by at most; the parts are held as shares of it.
    [mutating] void layPart(float4 v, bool multiplies, uint from, uint many, float most, inout float3 factors) {
        const float3 factor = v.xyz + (1.0f - v.w);
        const float lets = multiplies ? min((1.0f / 3.0f) * (factor.x + factor.y + factor.z) / most, 1.0f) : 1.0f - v.w;
        float before = 0.0f, after = 0.0f;  // in 65535ths
        for (uint i = from & ~1u; i < from + many; i += 2u) {
            const uint word = sPart[128u * i + lane];
            const float2 was = float2(float(word & 0xFFFFu), float(word >> 16));
            const bool2 is = uint2(i, i + 1u) >= from && uint2(i, i + 1u) < from + many;
            const float2 now = select(is, floor(was * lets + 0.5f), was);
            sPart[128u * i + lane] = uint(now.x) | uint(now.y) << 16;
            before += (is.x ? was.x : 0.0f) + (is.y ? was.y : 0.0f), after += (is.x ? now.x : 0.0f) + (is.y ? now.y : 0.0f);
        }
        before *= 1.0f / 65535.0f, after *= 1.0f / 65535.0f;
        if (multiplies) factors += (1.0f / float(kParts)) * float(many) * factor;
        else light += (1.0f / float(kParts)) * before * left * veil * v.xyz;
        mean += (1.0f / float(kParts)) * after;
    }
    [mutating] void close(bool multiplies, float most, float3 factors) {
        if (multiplies) left *= most * factors * (3.0f / max(factors.x + factors.y + factors.z, 1e-9f));
    }
};

#include "world_planes.slang"

// The next of a tile's layers from the front, with the neighbours that move as it does. `k`: where the last one ended.
struct Group {
    uint top, mask, is, flags;  // the first one, and which below it show; what the tile's words say of them together
    bool pictures;              // one shows itself, and not the lens's copies alone
    bool there;
    bool shares() { return pictures && (is & (SEEN_FINE | SEEN_FAR)) == (SEEN_FINE | SEEN_FAR); }  // its pixels read together
    __init(uint* found, inout uint k) {
        top = mask = is = flags = 0u, pictures = there = false;
        while (k > 0u) {
            const uint word = found[(k - 1u) / 8u];
            if (word == 0u) {  // nothing of these eight
                k = (k - 1u) / 8u * 8u;
                continue;
            }
            top = --k, flags = flagsOf(k), is = word >> (4u * (k % 8u));
            mask = (is & SEEN_SHOWS) != 0u ? 1u : 0u, pictures = mask != 0u && (flags & WORLD_IS_SHARP) != 0u;
            while ((flagsOf(k) & WORLD_IS_WITH) != 0u && (is & SEEN_HIDES) == 0u) {
                --k;
                const uint next = found[k / 8u] >> (4u * (k % 8u));
                if ((next & SEEN_SHOWS) != 0u) mask |= 1u << (top - k), is |= next, pictures = pictures || (flagsOf(k) & WORLD_IS_SHARP) != 0u;
            }
            if (mask == 0u) continue;
            there = true;
            return;
        }
    }
};

// `SHARES`: a tile where a picture itself moves, which its pixels read together, and no other; without it, all others. With
// planes among the layers, either.
void layTile<let TURNS : bool, let BLURS : bool, let SMEARS : bool, let PLANES : bool, let SHARES : bool>(uint3 group, uint lane) {
    const uint slot = group.y * g.columns + group.x;
    if (slot >= g.count) return;
    const uint tile = g.begin + slot, each = wordsEach();
    const uint2 corner = kTile * uint2(tile % across(), tile / across()), pixel = corner + uint2(lane & 15u, lane >> 4);
    const bool inside = pixel.x < g.width && pixel.y < g.height;
    if (!SHARES && !(PLANES && SMEARS) && !inside) return;
    const float2 q = float2(pixel);
    uint* found = g.seen + tile * each;
    bool several = false;
    if (SMEARS) {
        uint moving = 0u;
        bool shares = false;
        for (uint k = g.layers; k > 0u;) {
            const Group of = Group(found, k);
            if (of.there && (of.flags & WORLD_IS_SMEARED) != 0u && (of.is & SEEN_FINE) != 0u) {
                ++moving;
                shares = shares || of.shares();
            }
            if ((of.is & SEEN_HIDES) != 0u) break;
        }
        if (!PLANES && shares != SHARES) return;
        several = moving > 1u && g.alone == 0u;
    }
    Laid s = Laid(lane);
    if (!inside) s.left = float3(0.0f);
    Planes planes;
    if (PLANES) planes = Planes(planeWords(tile), found, pixel);
    const uint stop = PLANES ? planes.hides() : 0u;
    // The planes that are left behind the last layer. A compiler writes all of what lays a plane into each place that asks for it, so
    // where the shutter is open, which makes that long, they are a turn of their own of this loop; else after it, which is faster.
    const bool turn = PLANES && SMEARS;
    for (uint k = g.layers; turn || k > 0u;) {
        const Group of = Group(found, k);
        const bool last = !of.there || of.top < stop;
        if (last && !turn) break;
        const uint top = last ? 0u : of.top, mask = last ? 0u : of.mask, flags = last ? 0u : of.flags;
        if (PLANES) planes.ready<TURNS, BLURS, SMEARS>(s, last ? -1 : int(top), corner, lane);
        const bool open = any(s.left > 0.0f) && s.mean > 0.0f, multiplies = (flags & WORLD_IS_MULTIPLY) != 0u;
        uint4* L = layerOf(top);
        float4 mean = float4(0.0f);  // the layer's over the shutter,
        bool apart = false;          // or it is laid part by part
        const bool fine = (of.is & SEEN_FINE) != 0u, moves = SMEARS && !last && (flags & WORLD_IS_SMEARED) != 0u, shares = (PLANES || SHARES) && moves && of.shares();  // the same in the tile
        uint parts = 4u, reads = 1u, pieces = 1u;
        float2 back = float2(0.0f), on = float2(0.0f);
        Path p = {};
        Half h[2] = { {}, {} };
        Layers<TURNS, BLURS> layers;
        layers.top = top, layers.mask = mask;
        if (last) {
        } else if (PLANES && (flags & WORLD_IS_LEANING) != 0u) {
            const uint4 head = L[WORLD_FLAGS / 4];
            float4 v[2];
            meanOfPlane<SMEARS>(head.y, pixel, corner, lane, v);
            mean = float4(asfloat(head.w) * v[0].xyz, (flags & WORLD_IS_PLUS) != 0u ? 0.0f : asfloat(head.z) * v[0].w);
        } else if (!moves) {
            if (open) mean = together<TURNS, BLURS, false>(top, mask, q);
        } else {
            back = gain(L, 0u, q), on = gain(L, 1u, q);
            const float grain = asfloat(L[WORLD_SHARE / 4].y);
            apart = fine && several;
            if (!shares) {
                // Along its own way: a picture itself in a few reads, and the lens's copies by the card's filter, whose reads take
                // sixteen cells along a straight line; on a very long way they lie further apart.
                const float way = length(back) + length(on), cells = cellsOn(L, way);
                if (of.pictures) parts = fine ? stepsFor(min(pathIn(L, float2(corner) + 7.5f, grain), 8.0f)) : 4u;
                else if (apart) parts = max(stepsFor(way / grain), 4u), reads = clamp(uint(ceil(cells / float(16u * parts))), 1u, 4u);
                else if (fine) parts = clamp(uint(ceil(max(0.25f * cells, sqrt(2.0f * length(back + on) / grain)))), 1u, 32u);
            } else {
                pieces = piecesOf(layers, float2(corner), grain), parts = max(stepsFor(pathIn(L, float2(corner) + 7.5f, grain)), 2u * pieces);
                if (lane < pieces) sPath[lane] = pathOf(layers, float2(corner), grain, lane, pieces);
                GroupMemoryBarrierWithGroupSync();
                if (pieces == 1u) {
                    p = sPath[0];
                    readShared(layers, p, lane);
                    if (open) {
                        h[0] = halfOf(p, q - p.centre, back, float2(0.0f)), h[1] = halfOf(p, q - p.centre, float2(0.0f), on);
                        mean = 0.5f * (meanOf(p, h[0], 0.0f, 1.0f) + meanOf(p, h[1], 0.0f, 1.0f));
                    }
                    // Not there, or all there with nothing before it, the parts would tell nothing more.
                    apart = apart && !(all(mean < 1.0f / 16384.0f) || (s.even && mean.w >= 1.0f - 1.0f / 1024.0f));
                }
            }
            if (PLANES && apart && open && (!shares || pieces > 1u)) mean = together<TURNS, BLURS, false>(top, mask, q);  // what it covers, about, where a plane meets it
        }
        // The planes before this layer, which only one that shows here asks for: they meet one another whole else. The cover of
        // one that adds or multiplies doesn't tell where it is.
        if (PLANES && (last || apart || any(mean > 0.0f))) s.veil = planes.upTo<TURNS, BLURS, true>(s, last ? -1 : int(top), mask, (flags & (WORLD_IS_PLUS | WORLD_IS_MULTIPLY)) != 0u ? 0.0f : mean.w);
        if (last) break;
        const float most = multiplies ? max(asfloat(L[WORLD_FLAGS / 4].w) * decode1(asfloat(L[WORLD_MOST / 4].w)), 1.0f) : 1.0f;
        float3 factors = float3(0.0f);
        if (apart && open) s.open();
        if (moves && !shares && open) {
            const float step = 1.0f / float(parts * reads);
            float2 from = q + back;
            for (uint i = 0u; i < parts; ++i) {
                float4 v = float4(0.0f);
                if (of.pictures) v = together<TURNS, BLURS, true>(top, mask, along(q, back, on, (float(i) + 0.5f) / float(parts)));
                else
                    for (uint r = 0u; r < reads; ++r) {
                        const float2 to = along(q, back, on, float(i * reads + r + 1u) * step);
                        v += (1.0f / float(reads)) * togetherAlong(top, mask, 0.5f * (from + to), to - from);
                        from = to;
                    }
                if (apart) s.layPart(v, multiplies, i * kParts / parts, kParts / parts, most, factors);
                else mean += v * (1.0f / float(parts));
            }
        } else if (shares && (pieces > 1u || apart)) {
            const uint each = parts / pieces;
            for (uint n = 0u; n < pieces; ++n) {
                if (pieces > 1u) p = sPath[n], readShared(layers, p, lane);
                if (!open) continue;
                if (pieces > 1u) {
                    const Piece at = Piece(back, on, n, pieces);
                    const float2 o = q + at.middle - p.centre;
                    h[0] = halfOf(p, o, at.back, float2(0.0f)), h[1] = halfOf(p, o, float2(0.0f), at.on);
                }
                if (!apart) {
                    mean += (0.5f / float(pieces)) * (meanOf(p, h[0], 0.0f, 1.0f) + meanOf(p, h[1], 0.0f, 1.0f));
                    continue;
                }
                float4 before = float4(0.0f);  // the sum up to where the part begins
                for (uint i = 0u; i < each; ++i) {
                    const uint half_ = 2u * i / each, in = i - half_ * (each / 2u);
                    const float step = 2.0f / float(each), a = float(in) * step;
                    float4 v;
                    if (abs(h[half_].to - h[half_].from) * step < 1.0f) v = meanOf(p, h[half_], a, a + step);
                    else {
                        const float from = h[half_].from, across = h[half_].to - from;
                        if (in == 0u) before = upTo(p, h[half_], from);
                        const float4 after = upTo(p, h[half_], from + across * (a + step));
                        v = max((after - before) * (1.0f / (across * step)), float4(0.0f));
                        before = after;
                    }
                    s.layPart(v, multiplies, (n * each + i) * kParts / parts, kParts / parts, most, factors);
                }
            }
        }
        if (open && !apart) s.lay(mean, multiplies);
        if (open && apart) s.close(multiplies, most, factors);
        if (PLANES) planes.passed<TURNS, BLURS, SMEARS>(s, k);
        if ((of.is & SEEN_HIDES) != 0u) {
            s.left = float3(0.0f);
            break;
        }
    }
    if (PLANES && !turn) planes.ready<TURNS, BLURS, SMEARS>(s, -1, corner, lane), planes.upTo<TURNS, BLURS, false>(s, -1, 0u, 0.0f);
    if (inside) g.picture[pixel] = roundHalf4(float4(s.light + s.mean * s.left * g.background.xyz, 1.0f));
}

// For the tests: every pixel by itself, all layers at each of g.exact instants.
[shader("compute")]
[numthreads(8, 8, 1)]
void layExact(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y >= g.height) return;
    const float2 q = float2(t.xy);
    float3 light = float3(0.0f);
    for (uint i = 0u; i < g.exact; ++i) {
        float3 left = float3(1.0f);
        for (uint k = g.layers; k > 0u; --k) {
            uint4* L = (uint4*)g.table + WORLD_LAYER_WORDS / 4 * (k - 1u);
            const uint4 head = L[WORLD_FLAGS / 4];
            const bool smeared = (head.x & WORLD_IS_SMEARED) != 0u;
            const float4 v = throughLens<true, true, false>(L, head.x, smeared ? along(q, gain(L, 0u, q), gain(L, 1u, q), (float(i) + 0.5f) / float(g.exact)) : q);
            const float3 c = asfloat(head.w) * v.xyz;
            const float a = asfloat(head.z) * v.w;
            if ((head.x & WORLD_IS_MULTIPLY) != 0u) left *= c + (1.0f - a);
            else {
                light += left * c;
                if ((head.x & WORLD_IS_PLUS) == 0u) left *= 1.0f - a;
            }
        }
        light += left * g.background.xyz;
    }
    g.picture[t.xy] = roundHalf4(float4(light * (1.0f / float(g.exact)), 1.0f));
}
