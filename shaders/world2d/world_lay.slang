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
    uint copies;      // the handles of the lens copies' textures, then those drawn for the frame
    uint begin;       // the first tile
    uint count;       // and how many; to world2d.ask and world2d.looks, how many looks a pixel has where more than itself spreads its things
    uint columns;     // groups in a row of the dispatch
    uint planes;      // products: at last the planes' pictures
    uint planesAt;    // their records, in the table
    float4 background;  // light; and a uint for the tests: layExact's instants, and to the others whether each layer's mean is by itself
    uint room;        // words of what they ask
    uint part;        // so many of the pixels that ask are one dispatch's: a multiple of 64
    uint* asking;     // which pixels ask, as means don't tell what their planes show; and
    uint* asked;      // what
    uint64_t cells;     // where those handles begin; Metal has no pointer to them in a pushed block
    DescriptorHandle<RWTexture2D<float4>> picture;
    DescriptorHandle<SamplerState> smooth;
};
[[vk::push_constant]] ConstantBuffer<World> g;

uint tests() { return asuint(g.background.w); }

static const uint kTile = 16u;
uint across() { return (g.width + kTile - 1u) / kTile; }
uint wordsEach() { return (g.layers + 7u) / 8u; }

#include "world_shutter.slang"
// How many cells a way crosses, of the finest copy that `together`'s layers have.
float cellsOn(uint top, uint mask, float way) {
    float most = 0.0f;  // cells to a pixel, squared
    while (mask != 0u) {
        uint4* L = layerOf(top - firstbitlow(mask));
        mask &= mask - 1u;
        for (uint c = 0u; c < 2u; ++c)
            if ((L[WORLD_FLAGS / 4].x & (uint(WORLD_IS_COPY) << c)) != 0u) {
                const float4 turn = asfloat(L[(WORLD_COPY + COPY_WORDS * c + COPY_TURN) / 4]);
                most = max(most, 0.5f * dot(turn, turn));
            }
    }
    return way * sqrt(most);
}

// ---- What shows under a tile --------------------------------------------------------------------------------------

struct Look {
    bool shows, fine, hides;
};
// The tiles of a picture under a box of its cells. `side`: of a part, tiles.
void lookAt(inout Look look, uint partsAt, uint2 parts, uint side, float2 low, float2 high) {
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
            const PartTile at = PartTile(partsAt, parts, int2(x, y), side);
            // A kept picture's kinds are numbers, a copy's word is as this shader's own.
            const bool kept = side == uint(LAYER_PART);
            uint word = 0u;
            if (at.there && kept) word = ((uint*)g.products[at.product])[at.own.y * at.tiles.x + at.own.x];
            else if (at.there) word = uint(nonuniform(((DescriptorHandle<Texture2D<float4>>*)g.cells)[at.product]).Load(int3(int2(copyWordAt(at.tiles, at.own)), 0)).x);
            const bool shows = kept ? (word & 7u) != LAYER_EMPTY : (word & SEEN_SHOWS) != 0u;
            look.shows = look.shows || shows;
            look.fine = look.fine || (kept ? layerFine(word) : (word & SEEN_FINE) != 0u);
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
            lookAt(look, head.y, L[LAYER_ACROSS / 4].xy, uint(LAYER_PART), min(x0, x1) + min(y0, y1) + from, max(x0, x1) + max(y0, y1) + from);
        }
    }
    for (uint c = 0u; c < 2u; ++c) {
        if ((flags & (uint(WORLD_IS_COPY) << c)) == 0u) continue;
        uint4* C = L + (WORLD_COPY + COPY_WORDS * c) / 4;
        const float4 turn = asfloat(C[0]);
        const float2 from = asfloat(C[1].xy), x0 = turn.xy * low.x, x1 = turn.xy * high.x, y0 = turn.zw * low.y, y1 = turn.zw * high.y;
        lookAt(look, C[2].x, C[1].zw, uint(COPY_PART), min(x0, x1) + min(y0, y1) + from, max(x0, x1) + max(y0, y1) + from);
    }
    if (!look.shows) return 0u;
    const bool over = (flags & (WORLD_IS_PLUS | WORLD_IS_MULTIPLY)) == 0u && asfloat(head.z) == 1.0f;
    const float2 middle = float2(kTile * tile) + 7.5f;
    const bool far = (flags & WORLD_IS_SMEARED) != 0u && pathIn(L, middle, asfloat(L[WORLD_SHARE / 4].y)) > kAlone;
    return SEEN_SHOWS | (far ? SEEN_FAR : 0u) | (look.fine ? SEEN_FINE : 0u) | (look.hides && over ? SEEN_HIDES : 0u);
}

#ifndef WORLD_LAYS_NOTHING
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
#endif

// The planes' words are behind the layers', one for each in every tile.
uint allTiles() { return across() * ((g.height + kTile - 1u) / kTile); }
uint* planeWords(uint tile) { return g.seen + allTiles() * wordsEach() + tile * g.planes; }

// ---- What asks for its looks (world_planes.slang) ------------------------------------------------------------------

// g.asking: which pixels ask: the groups of each dispatch, four numbers, ASK_PARTS of those; how many pixels; how many words their
// records would take; and from ASKING_LISTS on the first record of each. g.asked: such groups of those that ask for all looks, of
// those that ask for a few, and of those that ask for all of many things; how many of each; their first records; and the records.
// What a dispatch reads its groups from its kernel can't write to, so these are two. cpp/render/world2d/src/node.cpp has the same
// places (asked_of).
static const uint kLooksColumns = 64u, ASK_PARTS = 128u, ASKING_MANY = 4u * ASK_PARTS, ASKING_USED = ASKING_MANY + 1u, ASKING_LISTS = ASKING_MANY + 4u;
static const uint LOOKS_ALL = 0u, LOOKS_FEW = 1u, LOOKS_MANY = 2u, ASKED_MANY = 3u * 4u * ASK_PARTS, ASKED_LISTS = ASKED_MANY + 4u;
// A record: a pixel's things that lie among one another, what lies before them since its last record and what that lets
// through, what lies behind the last one, where the next one is, and one, or 0, and in the first what the pixel shows by means;
// and rows of each thing (world_planes.slang, "A pixel's looks").
static const uint RECORD_PIXEL = 0u, RECORD_MANY = 1u, RECORD_LIGHT = 2u, RECORD_LEFT = 5u, RECORD_REST = 8u, RECORD_BEHIND = 11u, RECORD_MEANS = 12u, RECORD_ITEMS = 16u, RECORD_ITEM = 20u;
static const uint RECORD_WIDE = 256u;  // of RECORD_MANY: it needs all looks
uint askedPixels() { return 4u * (g.room / (4u * (RECORD_ITEMS + 2u * RECORD_ITEM)) + 1u); }  // that have one, at most
uint* askedLooks(uint list) { return g.asked + ASKED_LISTS + list * askedPixels(); }
uint* askedRecords() { return g.asked + ASKED_LISTS + 3u * askedPixels(); }
void ask(uint record, bool wide) {
    uint at;
    InterlockedAdd(g.asking[ASKING_MANY], 1u, at);
    InterlockedMax(g.asking[4u * (at / g.part)], at % g.part / 64u + 1u);
    g.asking[ASKING_LISTS + at] = record | (wide ? 1u << 31 : 0u);
}
void askLooks(uint record, uint list) {
    uint at;
    InterlockedAdd(g.asked[ASKED_MANY + list], 1u, at);
    InterlockedMax(g.asked[4u * (list * ASK_PARTS + at / g.part) + 1u], at % g.part / kLooksColumns + 1u);
    askedLooks(list)[at] = record;
}
void clearAsked() {  // before anything asks
    for (uint i = 0u; i < 4u; ++i) g.asking[ASKING_MANY + i] = g.asked[ASKED_MANY + i] = 0u;
    // Every part that is dispatched, whether so many can ask or not.
    for (uint part = 0u; part < (g.part < askedPixels() ? ASK_PARTS : 1u); ++part) {
        *(uint4*)(g.asking + 4u * part) = uint4(0u, 1u, 1u, 0u);
        for (uint list = 0u; list < 3u; ++list) *(uint4*)(g.asked + 4u * (list * ASK_PARTS + part)) = uint4(kLooksColumns, 0u, 1u, 0u);
    }
}
// ---- Laying down --------------------------------------------------------------------------------------------------

// What moves hides at an instant what it hides then, so averaging each layer over the shutter by itself would let the
// background through where one ends and the next begins. Hence:
//  * neighbours that move alike, as those at one distance do, are laid on one another at every read, and are one from there;
//  * in a tile with two that move otherwise the shutter is so many parts. In each the layers lie on one another, by their
//    means over it, and then the parts are averaged. One that moves alone, over what stands still, needs no parts.
static const uint kParts = 16u;
// What a pixel's layers so far let through in each part, a half float, two parts to a word: a layer that multiplies may let
// through more than there was, or a thousandth. It lies here because a card has
// no registers for sixteen numbers that are found by an index: they would halve how many tiles it works on at once.
#ifdef WORLD_LAYS_NOTHING
groupshared uint sPart[1];
#else
groupshared uint sPart[256u * kParts / 2u];
#endif

struct Laid {
    float3 light;
    float3 left;         // what the layers so far let through, but for the parts' shares;
    bool even;           // which are one as long as all let through the same,
    float mean;          // and their mean
    uint lane;           // whose parts in sPart
    __init(uint lane_) {
        light = float3(0.0f), left = float3(1.0f), even = true, mean = 1.0f, lane = lane_;
    }
    // A layer that is the same over the shutter, or its mean where that does as well.
    [mutating] void lay(float4 v, bool multiplies) {
        if (!multiplies) light += (mean * left) * v.xyz;
        left *= multiplies ? v.xyz + (1.0f - v.w) : float3(1.0f - v.w);
    }
    [mutating] void open() {
        if (even)
            for (uint i = 0u; i < kParts / 2u; ++i) sPart[256u * i + lane] = 0x3C003C00u;  // 1
        even = false, mean = 0.0f;
    }
    // One read of a layer, for `many` parts from `from` on. The factors of one that multiplies are a colour for all parts and
    // a grey for each.
    [mutating] void layPart(float4 v, bool multiplies, uint from, uint many, inout float3 factors) {
        const float3 factor = v.xyz + (1.0f - v.w);
        const float lets = multiplies ? (1.0f / 3.0f) * (factor.x + factor.y + factor.z) : 1.0f - v.w;
        float before = 0.0f, after = 0.0f;
        for (uint i = from & ~1u; i < from + many; i += 2u) {
            const uint word = sPart[128u * i + lane];
            const float2 was = unpackHalf2(word);
            const bool2 is = uint2(i, i + 1u) >= from && uint2(i, i + 1u) < from + many;
            const float2 now = select(is, min(was * lets, float2(65504.0f)), was);
            sPart[128u * i + lane] = packHalf2(now.x, now.y);
            before += (is.x ? was.x : 0.0f) + (is.y ? was.y : 0.0f), after += (is.x ? now.x : 0.0f) + (is.y ? now.y : 0.0f);
        }
        if (multiplies) factors += (1.0f / float(kParts)) * float(many) * factor;
        else light += (1.0f / float(kParts)) * before * left * v.xyz;
        mean += (1.0f / float(kParts)) * after;
    }
    [mutating] void close(bool multiplies, float3 factors) {
        if (multiplies) left *= factors * (3.0f / max(factors.x + factors.y + factors.z, 1e-9f));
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

#ifndef WORLD_LAYS_NOTHING
// For the tests: every pixel by itself, all layers at each of so many instants.
[shader("compute")]
[numthreads(8, 8, 1)]
void layExact(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y >= g.height) return;
    const float2 q = float2(t.xy);
    float3 light = float3(0.0f);
    for (uint i = 0u; i < tests(); ++i) {
        float3 left = float3(1.0f);
        for (uint k = g.layers; k > 0u; --k) {
            uint4* L = (uint4*)g.table + WORLD_LAYER_WORDS / 4 * (k - 1u);
            const uint4 head = L[WORLD_FLAGS / 4];
            const bool smeared = (head.x & WORLD_IS_SMEARED) != 0u;
            const float4 v = throughLens<true, true, false>(L, head.x, smeared ? along(q, gain(L, 0u, q), gain(L, 1u, q), (float(i) + 0.5f) / float(tests())) : q);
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
    g.picture[t.xy] = roundHalf4(float4(light * (1.0f / float(tests())), 1.0f));
}
#endif
