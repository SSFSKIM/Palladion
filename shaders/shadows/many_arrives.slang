// How much of any of up to 64 lamps arrives at a surface, as engine.many_lamps leaves it (many_rays.slang makes it, shadows.h
// says when). A lamp that is wholly open or wholly hidden about a tile of 8 x 8 pixels is a bit of the tile's; of the rest a
// tile keeps six by name, whose shares each surface has in ten bits, as arrives.slang has three; lamps too weak for their
// edges to show are known by 4 x 4 pixels, in four bits. So a surface knows each lamp by itself, whatever their number,
// and reads its tile, two words of its own and, where there are such weak ones, the four blocks about it.
#pragma once
#include "../light/reach.slang"

struct ManyTile {
    uint2 open;   // the lamps of which all arrives, a bit each
    uint2 part;   // those known by blocks
    uint2 slots;  // the six kept by name, ten bits each: 1 + the lamp, or 0; and in the two bits above it whose share of that
                  // lamp it is: 0 a surface's matte and its mirrored light's alike, or 1 the matte's and in the slot after it, 2, the other's
    uint2 rest;   // more of them than six: those that share the last slot, which then has no name
};
static const uint kSlots = 6u, kLastSlot = 5u;
// Compared and not indexed: what a kernel indexes by a value it worked out lies in its slowest memory.
uint tenBits(uint2 v, uint k) { return (k < 3u ? v.x : v.y) >> (10u * (k < 3u ? k : k - 3u)) & 1023u; }
uint slotLamp(uint2 slots, uint k) { return tenBits(slots, k) & 127u; }  // from 1; 0: none
uint slotPart(uint2 slots, uint k) { return tenBits(slots, k) >> 7 & 3u; }
uint2 lampBit(uint lamp) { return lamp < 32u ? uint2(1u << lamp, 0u) : uint2(0u, 1u << (lamp - 32u)); }
uint nextLamp(inout uint2 lamps) {
    if (lamps.x != 0u) {
        const uint k = firstbitlow(lamps.x);
        lamps.x &= lamps.x - 1u;
        return k;
    }
    const uint k = firstbitlow(lamps.y);
    lamps.y &= lamps.y - 1u;
    return 32u + k;
}

// A surface that none of the blocks about it speaks for has lamps of its own: a record in place of its tile's.
struct ManyAlone {
    uint2 slots, shares, rest;  // as a tile's and a surface's
};
static const uint kAlone = 3u << 30;  // in the second word of a surface's shares: the rest of it is the record's number

struct ManyShares {
    ManyTile* tiles;    // then of each block of 4 x 4 kLampBlockWords words, and the ManyAlones
    uint2* rest;        // of pixels' other surfaces, by Surface::index
    DescriptorHandle<Texture2D<uint2>> first;  // of their first
    uint room;          // records of `rest`
    uint blocks, alone; // bytes from `tiles` to these
    uint aloneRoom;
    uint across, down;  // the tiles of a row, and rows
};
// Of a block: the surface that it remembers, its depth and its normal in 28 bits with its place, two bits each way, in the
// upper four (15: none), and then of each lamp 0 where nothing is known, or 1 to 15 for none to all.
static const uint kLampBlockWords = 10u;

// What a surface knows of its lamps. `lamps`: all that give it any light.
struct ManyKnown {
    uint2 lamps, open, slots, shares, rest;
    uint* near[4];  // the blocks about it
    float4 much;
    // Of its light that a surface scatters (x) and that it mirrors (y), of a lamp that the surface knows by itself; else false.
    bool told(uint lamp, out float2 o) {
        o = 1.0;
        if (hasLamp(open, lamp)) return true;
        o = 0.0;
        bool named = false;
        [ForceUnroll] for (uint k = 0; k < kSlots; ++k)
            if (slotLamp(slots, k) == lamp + 1u) {
                const float v = float(tenBits(shares, k)) * (1.0 / 1023.0);
                const uint part = slotPart(slots, k);
                named = true;
                if (part != 2u) o.x = v;
                if (part != 1u) o.y = v;
            }
        if (!named && hasLamp(rest, lamp)) o = float(shares.y >> 20 & 1023u) * (1.0 / 1023.0), named = true;
        return named;
    }
    // Whether it is one of the weak ones, told by blocks alone (many_rays.slang, kWeak).
    bool byBlocks(uint lamp) {
        float2 none;
        return hasLamp(lamps, lamp) && !told(lamp, none);
    }
    float2 share(uint lamp) {
        float2 own;
        if (told(lamp, own)) return own;
        float sum = 0.0, all = 0.0;
        [ForceUnroll] for (uint c = 0; c < 4; ++c)
            if (much[c] > 0.0) {
                const uint v = near[c][2u + (lamp >> 3)] >> (4u * (lamp & 7u)) & 15u;
                if (v != 0u) sum += much[c] * float(v - 1u), all += much[c];
            }
        return all > 0.0 ? sum / (all * 14.0) : 0.5;
    }
};
float3 blockPoint(SurfaceCamera c, int2 block, uint2 seen) {
    const uint at = seen.y >> 28;
    const float2 px = float2(block * 4 + int2(at & 3u, at >> 2)) + 0.5;
    const float3 aside = c.across * px.x + c.down * px.y;
    return c.origin + c.ahead * asfloat(seen.x) + aside * (c.perspective != 0.0 ? asfloat(seen.x) : 1.0);
}
// Whether two surfaces lie alike, 0 to 1: `on`, off the first's plane, whose normal is `flat`, by less than a few of its
// pixels; `turned`: the cosine between their shaded normals.
float liesAlike(float3 at, float3 flat, float pixel, float3 on, float turned) {
    return saturate(4.0 * turned - 3.0) * saturate(2.0 - abs(dot(on - at, flat)) / (pixel * 1.5 + 1e-7));
}
// The four blocks about a pixel, each by how near it is and by how alike it lies.
void blocksAbout(uint* blocks, SurfaceCamera camera, uint2 count, int2 p, float3 at, float3 flat, float3 normal, float pixel, out uint* near[4], out float4 much) {
    const float2 u = (float2(p) + 0.5) * 0.25 - 0.5;
    const int2 corner = int2(floor(u));
    const float2 f = (u - float2(corner)) * 0.8 + 0.1;
    much = float4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const int2 b = clamp(corner + int2(c & 1u, c >> 1), 0, int2(count) - 1);
        near[c] = blocks + kLampBlockWords * (uint(b.y) * count.x + uint(b.x));
        const uint2 seen = uint2(near[c][0], near[c][1]);
        much[c] = seen.y >> 28 == 15u ? 0.0 : much[c] * liesAlike(at, flat, pixel, blockPoint(camera, b, seen), dot(fromOctahedral(seen.y & 0xfffffffu, 14), normal));
    }
}
ManyTile tileAt(ManyShares v, int2 p) { return v.tiles[uint(p.y >> 3) * v.across + uint(p.x >> 3)]; }
// What a pixel's first surface knows of one lamp by itself, as manyAt has it: false where blocks or a record of its own are to be read.
bool firstTold(ManyShares v, int2 p, uint lamp, out float2 o) {
    const uint2 shares = v.first.Load(int3(p, 0));
    const ManyTile t = tileAt(v, p);
    ManyKnown k = {};
    k.open = t.open, k.slots = t.slots, k.shares = shares, k.rest = t.rest;
    return (k.told(lamp, o) || !hasLamp(t.part, lamp)) && shares.y < kAlone;
}
// What the tiles about a pixel say of all lamps at once. A weak one is told by blocks, which have no grain.
struct ManyAbout {
    uint2 open;  // the lamps of which all arrives in each of them
    uint2 near;  // or some may, by blocks or all
    uint2 some;  // of which something is told in one of them, but by blocks
    uint2 weak;  // and those by blocks
    // Whether they all say of it all or nothing as `here` does; `strict`: where one is weak is no answer.
    bool alike(uint lamp, float here, bool strict) {
        if (strict && hasLamp(weak, lamp)) return false;
        return here == 1.0 ? hasLamp(strict ? open : near, lamp) : here == 0.0 && !hasLamp(some, lamp);
    }
};
void aboutTile(inout ManyAbout o, ManyTile t) {
    uint2 kept = t.open | t.rest;
    [ForceUnroll] for (uint k = 0; k < kSlots; ++k) {
        const uint name = slotLamp(t.slots, k);
        if (name != 0u) kept |= lampBit(name - 1u);
    }
    o.open &= t.open, o.near &= t.open | t.part, o.some |= kept & ~t.part, o.weak |= t.part;
}
// `asked`: of which lamps it is to be known; the blocks are read only where one of those is told by them.
ManyKnown manyAt(ManyShares v, SurfaceCamera camera, int2 p, Surface s, float3 at, uint2 asked = ~0u) {
    ManyKnown o = {};
    const uint2 shares = s.index == kFirstSurface ? v.first.Load(int3(p, 0)) : s.index < v.room ? v.rest[s.index] : 0u;
    if (shares.y >= kAlone) {
        const uint k = shares.y & ~kAlone;
        if (k >= v.aloneRoom) return o;  // the frame is drawn again
        const ManyAlone a = ((ManyAlone*)(uint64_t(v.tiles) + uint64_t(v.alone)))[k];
        o.slots = a.slots, o.shares = a.shares, o.rest = a.rest;
    } else {
        const ManyTile t = tileAt(v, p);
        o.open = t.open, o.slots = t.slots, o.shares = shares, o.rest = t.rest;
        o.lamps = t.open | t.part;
        if (any((t.part & asked) != 0u)) blocksAbout((uint*)(uint64_t(v.tiles) + uint64_t(v.blocks)), camera, uint2(v.across, v.down) * 2u, p, at, s.flat, s.normal, camera.perspective != 0.0 ? camera.pixel * s.depth : camera.pixel, o.near, o.much);
    }
    o.lamps |= o.rest;
    [ForceUnroll] for (uint k = 0; k < kSlots; ++k) {
        const uint name = slotLamp(o.slots, k);
        if (name != 0u) o.lamps |= lampBit(name - 1u);
    }
    return o;
}
