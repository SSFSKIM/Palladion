// N5 G.1: P's records to motion.overlay.v2 and ids.v1. A tile is 16 x 16.
// Every tile gets a record of the overlay's: its one value if it is empty or
// flat, else where its pixels are. Only an edged tile's pixels are stored, 256
// together: the simple ones by a group a tile, the complex ones by another. So
// no two entries write one place (the lists: coverage2d/streams.h; P's
// records: record.h). No subgroup operation, no group memory, no barrier.
//
// With COVERAGE2D_FOUND (the check build, coverage2d_compose_found.slang)
// each tile also writes what its loops did, which a test compares with the
// counts the passes were priced by. COVERAGE2D_FAULT_* are the harness's
// controls (CMakeLists.txt): one bounded fault each, that has to be seen.
#include "coverage2d_paint.slang"
#include "overlay_record.slang"

struct Compose {
    uint* tiles;
    uint* words;
    uint* paints;    // the paint table
    uint4* pixels;   // the overlay's: a stored tile's 256 places are together (an opaque one's, by halves)
    uint4* records;  // the overlay's: one a tile
    uint* found;     // the check build: eight words a tile
    uint width;
    uint height;
    uint begin;      // the chunk's first tile, in its list
    uint count;      // and how many
    uint list;       // the list's first word in `tiles` (flat: of the flat pairs)
    uint values;     // first word of the flat tiles' values
    uint empties;    // tiles of the empty list, the first of the records' and the flat ids'
    uint flats;      // tiles of the flat list, which come next
    uint edged;      // the edged list's first word: its tiles are the records' last
    uint points;     // the four 3D positions' samples, a byte each
    uint columns;    // groups in a row of the dispatch
    uint base;       // 1 + the row that the draws lie on; 0: on nothing. With PAINTS, whose kernels write the ids or not as
                     // this says and are made once, the highest bit is that they do
    uint ends;       // the groups' ends' first word in `paints`
    uint one;        // of the levels' kernels, not 0: the list's tiles have one value each, which goes to `records`, 256 tiles
                     // a group; and this is the word of `tiles` that says how many
    DescriptorHandle<WTexture2D<uint>> ids;
};
[[vk::push_constant]] ConstantBuffer<Compose> g;

#ifdef COVERAGE2D_FOUND
static const bool kCheck = true;
groupshared uint sFound[4];
void foundStart(uint lane) {
    if (lane == 0u) [ForceUnroll] for (uint k = 0u; k < 4u; ++k) sFound[k] = 0u;
    GroupMemoryBarrierWithGroupSync();
}
// A lane's trips through the loop over the entries, the payload words it
// read, the most of them for one pixel, and its trips through the batches.
void foundAdd(uint trips, uint payload, uint pixel, uint batches) {
    InterlockedMax(sFound[0], trips);
    InterlockedAdd(sFound[1], payload);
    InterlockedMax(sFound[2], pixel);
    InterlockedMax(sFound[3], batches);
}
void foundEnd(uint lane, uint tile, uint at) {
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) [ForceUnroll] for (uint k = 0u; k < 4u; ++k) g.found[8u * tile + at + k] = sFound[k];
}
#else
static const bool kCheck = false;
#endif

uint columns() { return (g.width + 15u) / 16u; }
uint2 pixelOf(uint tile, uint q) {
    return uint2(tile % columns() * 16u + (q & 15u), tile / columns() * 16u + (q >> 4));
}
bool inside(uint2 p) { return p.x < g.width && p.y < g.height; }
void storeId(uint2 at, uint entity) {
    uint2 p = at;
#ifdef COVERAGE2D_FAULT_ID_SHIFTED
    p.x = (p.x + 1u) % g.width;
#endif
    g.ids.Store(p, entity);
}
// A producer may put a stored tile's pixels anywhere; these are where all
// tiles in order would put them.
uint placeOf(uint tile) { return 256u * tile; }
// Whether all of an edged tile is opaque, which its record says: it begins at the last draw that hides all below.
bool opaqueTile(uint* record) {
    return PAINTS != 0 && (based() || (record[(record[1] & 1u) != 0u ? 10u : 2u] >> 30) == 1u);
}
void store<let IDS : bool>(uint tile, uint q, uint2 p, uint4 y5, uint entity, bool opaque) {
    if (opaque) ((uint2*)(g.pixels + placeOf(tile)))[q] = y5.xy;
    else g.pixels[placeOf(tile) + q] = y5;
    if (IDS && (PAINTS == 0 || (g.base >> 31) != 0u)) storeId(p, entity);
}

struct Row {
    uint4 color;
    uint4 rest;
    float keep() { return asfloat(rest[PAINT_KEEP - 4]); }
    uint entity() { return rest[PAINT_ENTITY - 4]; }
    uint what() { return PAINTS != 0 ? rest[PAINT_WHAT - 4] : 0u; }
};
Row rowOf(uint entry) {
    uint4* at = (uint4*)g.paints + PAINT_WORDS / 4 * (entry & 0x3FFFFFFFu);
    return Row(at[0], at[1]);
}
Drawn drawnAt(Row row, uint2 pixel) { return drawn(g.paints, row.color, row.keep(), row.what(), pixel); }
bool based() { return PAINTS != 0 && (g.base & 0x7FFFFFFFu) != 0u; }
uint4 baseColor() {
    if (!based()) return uint4(0u);
    return rowOf((g.base & 0x7FFFFFFFu) - 1u).color;
}

// What the draws so far leave at the four 3D positions, and the last draw
// over the first of them.
struct Points {
    float4 keep;
    uint entity;
    [mutating] void reset() {
        keep = float4(based() ? 0.0f : 1.0f);
        entity = 0u;
    }
    [mutating] void cover(uint bits, float k, Row row) {
        if ((bits & 1u) != 0u) {
            keep.x *= k;
            entity = row.entity();
        }
        if ((bits & 2u) != 0u) keep.y *= k;
        if ((bits & 4u) != 0u) keep.z *= k;
        if ((bits & 8u) != 0u) keep.w *= k;
    }
};

// A record as one pixel walks it. An edged entry covers the pixel wholly,
// not at all, or by a payload.
struct Walk {
    uint* record;
    uint entries, first, chunks;  // counts and word offsets in the record
    uint pair, bit, complex;      // the pixel's pair of rows, its bit there, and that pair's complex pixels
    uint edged;                   // edged entries met

    __init(uint offset, uint q) {
        record = g.words + offset;
        entries = record[0];
        const bool block = (record[1] & 1u) != 0u;
        first = block ? 10u : 2u;
        chunks = first + entries;
        pair = q >> 5;
        bit = q & 31u;
        complex = block ? record[2u + pair] : 0u;
        edged = 0u;
    }
    bool isComplex() { return ((complex >> bit) & 1u) != 0u; }

    // 0: not covered. 1: wholly. Else the payload's word in the record.
    [mutating] uint next(uint entry) {
        if ((entry >> 31) == 0u) return 1u;
        const uint chunk = record[chunks + 8u * edged + pair];
        ++edged;
        if (chunk == 0u) return 0u;
        const uint r0 = record[chunk], r1 = record[chunk + 1u];
        const uint touched = (r0 >> 16) | (r1 & 0xFFFF0000u);
        if (((touched >> bit) & 1u) == 0u) return (((r0 & 0xFFFFu) | (r1 << 16)) >> bit) & 1u;
        const uint before = touched & ((1u << bit) - 1u);
        return chunk + 2u + countbits(before) + countbits(before & complex);
    }
};

uint slotOf(uint3 group) { return group.y * g.columns + group.x; }

struct Flat {
    uint tile;
    uint4 y5;
    uint entity;
};
// Of the empty list and the flat one after it.
Flat flatAt(uint i) {
    if (i < g.empties) {
        const uint4 base = baseColor();
        return Flat(g.tiles[i], based() ? packY5(base, float4(0.0f)) : uint4(0u), 0u);
    }
    let pair = g.tiles + g.list + 2u * (i - g.empties);
    let value = g.tiles + g.values + 5u * pair[1];
    return Flat(pair[0], uint4(value[0], value[1], value[2], value[3]), value[4]);
}

// A lane a tile.
[shader("compute")]
[numthreads(64, 1, 1)]
void coverage_records(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint slot = 64u * slotOf(group) + lane;
    if (slot >= g.count) return;
    const uint i = g.begin + slot;
#ifdef COVERAGE2D_FAULT_EMPTY_SKIPPED
    if (i == 0u) return;
#endif
    if (i >= g.empties + g.flats) {
        let pair = g.tiles + g.edged + 2u * (i - g.empties - g.flats);
        const uint tile = pair[0];
        g.records[tile] = uint4(opaqueTile(g.words + pair[1]) ? OVERLAY_OPAQUE : OVERLAY_STORED, placeOf(tile), 0u, 0u);
        return;
    }
    Flat f = flatAt(i);
#ifdef COVERAGE2D_FAULT_COLOUR_STEP
    if (i == 0u) f.y5.x ^= 1u;
#endif
    g.records[f.tile] = f.y5;
#ifdef COVERAGE2D_FOUND
    [ForceUnroll] for (uint k = 0u; k < 8u; ++k) g.found[8u * f.tile + k] = 0u;
#endif
}

// The ids of the empty and the flat tiles, where they are asked for.
[shader("compute")]
[numthreads(256, 1, 1)]
void coverage_flat_ids(uint3 group : SV_GroupID, uint q : SV_GroupIndex) {
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    const Flat f = flatAt(g.begin + slot);
    const uint2 p = pixelOf(f.tile, q);
    if (inside(p)) storeId(p, f.entity);
}

void edgedTile<let IDS : bool>(uint3 group, uint q) {
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    let pair = g.tiles + g.list + 2u * (g.begin + slot);
    const uint tile = pair[0];
    const uint2 p = pixelOf(tile, q);
    Walk w = Walk(pair[1], q);
    const bool mine = !w.isComplex();
#ifdef COVERAGE2D_FOUND
    foundStart(q);
    uint read = 0u, trips = 0u;
#endif
    if (mine && (kCheck || inside(p))) {
        uint4 c = baseColor();
        Points at;
        at.reset();
        for (uint j = 0u; j < w.entries; ++j) {
#ifdef COVERAGE2D_FOUND
            ++trips;
#endif
            const uint entry = w.record[w.first + j];
            const uint hit = w.next(entry);
            if (hit == 0u) continue;
            let row = rowOf(entry);
            const Drawn d = drawnAt(row, p);
#if PAINTS
            const uint v = hit == 1u ? 65536u | (15u << 17) : w.record[hit];
            c = blend(d.mode, c, scaled(d.color, v & 0x1FFFFu));
            at.cover(v >> 17, d.keep, row);
#else
            if (hit == 1u) {
                c = blend(d.mode, c, d.color);
                at.cover(15u, d.keep, row);
            } else {
                const uint v = w.record[hit];
                c = blend(d.mode, c, scaled(d.color, v & 0x1FFFFu));
                at.cover(v >> 17, d.keep, row);
            }
#endif
#ifdef COVERAGE2D_FOUND
            if (hit != 1u) ++read;
#endif
        }
        if (inside(p)) store<IDS>(tile, q, p, packY5(c, at.keep), at.entity, opaqueTile(w.record));
    }
#ifdef COVERAGE2D_FOUND
    foundAdd(trips, read, read, 0u);
    foundEnd(q, tile, 0u);
    // A tile with no complex pixel is in no later pass, which would write these.
    uint any = 0u;
    if ((w.record[1] & 1u) != 0u) [ForceUnroll] for (uint k = 0u; k < 8u; ++k) any |= w.record[2u + k];
    if (any == 0u && q < 4u) g.found[8u * tile + 4u + q] = 0u;
#endif
}

#if PAINTS
uint shift(uint k) { return inBlock(k).x + 16u * inBlock(k).y; }
// A block's bits, of a pair of rows' from its first on.
uint compact(uint rows) {
    uint r = 0u;
    [ForceUnroll] for (uint y = 0u; y < kDown; ++y) r |= ((rows >> (16u * y)) & ((1u << kAcross) - 1u)) << (kAcross * y);
    return r;
}
// What a block's pixels have so far, or a level of them.
struct Pixels {
    Block color;
    float4 keep[kBlock];
    uint entity[kBlock];
    static Pixels of(uint4 c, float keep, uint entity) {
        Pixels r;
        [ForceUnroll] for (uint k = 0u; k < kBlock; ++k) {
            r.color.color[k] = c;
            r.keep[k] = float4(keep);
            r.entity[k] = entity;
        }
        return r;
    }
    static Pixels base() { return of(baseColor(), based() ? 0.0f : 1.0f, 0u); }
};
// A record as a block of simple pixels walks it, a lane a block.
struct BlockWalk {
    uint* record;
    uint2 corner, origin;  // the block's first pixel in the tile and in the frame
    uint entries, first, chunks;
    uint pair, start;      // it lies in one pair of rows; pixel k's bit there is start + shift(k)
    uint complex, mine;    // that pair's complex pixels, and which of the block's this kernel draws
    uint edged;

    __init(uint offset, uint tile, uint lane) {
        record = g.words + offset;
        corner = blockAt(lane);
        origin = pixelOf(tile, 0u) + corner;
        entries = record[0];
        const bool block = (record[1] & 1u) != 0u;
        first = block ? 10u : 2u;
        chunks = first + entries;
        pair = corner.y >> 1;
        start = corner.x + 16u * (corner.y & 1u);
        complex = block ? record[2u + pair] : 0u;
        mine = 0u;
        [ForceUnroll] for (uint k = 0u; k < kBlock; ++k)
            if (inside(origin + inBlock(k)) && ((complex >> (start + shift(k))) & 1u) == 0u) mine |= 1u << k;
        edged = 0u;
    }
    // Draws an entry over `to`.
    [mutating] void draw(uint entry, inout Pixels to) {
        uint touched = 0u, met = mine, chunk = 0u;
        if ((entry >> 31) != 0u) {
            chunk = record[chunks + 8u * edged + pair];
            ++edged;
            if (chunk == 0u) return;
            const uint r0 = record[chunk], r1 = record[chunk + 1u];
            touched = (r0 >> 16) | (r1 & 0xFFFF0000u);
            met &= compact((touched | (r0 & 0xFFFFu) | (r1 << 16)) >> start);
        }
        if (met == 0u) return;
        const Row row = rowOf(entry);
        const uint what = row.what();
        Block s = Block::of(g.paints, row.color, what, origin, met);
        float through[kBlock];
        [ForceUnroll] for (uint k = 0u; k < kBlock; ++k) through[k] = s.through(k, what, row.keep());
        uint points = 0xFFFFFFFFu;  // four bits a pixel
        const uint edges = met & compact(touched >> start);
        if (edges != 0u)
            [ForceUnroll] for (uint k = 0u; k < kBlock; ++k) {
                if (((edges >> k) & 1u) == 0u) continue;
                const uint before = touched & ((1u << (start + shift(k))) - 1u);
                const uint v = record[chunk + 2u + countbits(before) + countbits(before & complex)];
                s.color[k] = scaled(s.color[k], v & 0x1FFFFu);
                points &= ~(((~v >> 17) & 15u) << (4u * k));
            }
        to.color.lay(PAINT_BLEND(what), s, met);
        [ForceUnroll] for (uint k = 0u; k < kBlock; ++k) {
            if (((met >> k) & 1u) == 0u) continue;
            const uint bits = points >> (4u * k);
            if ((bits & 1u) != 0u) {
                to.keep[k].x *= through[k];
                to.entity[k] = row.entity();
            }
            if ((bits & 2u) != 0u) to.keep[k].y *= through[k];
            if ((bits & 4u) != 0u) to.keep[k].z *= through[k];
            if ((bits & 8u) != 0u) to.keep[k].w *= through[k];
        }
    }
    void put<let IDS : bool>(uint tile, Pixels of) {
        const bool opaque = opaqueTile(record);
        [ForceUnroll] for (uint k = 0u; k < kBlock; ++k) {
            const uint2 at = corner + inBlock(k);
            if (((mine >> k) & 1u) != 0u) store<IDS>(tile, at.x + 16u * at.y, origin + inBlock(k), packY5(of.color.color[k], of.keep[k]), of.entity[k], opaque);
        }
    }
};
// The same as edgedTile, a block of pixels a lane.
void edgedBlocks<let IDS : bool>(uint3 group, uint lane) {
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    let pair = g.tiles + g.list + 2u * (g.begin + slot);
    BlockWalk w = BlockWalk(pair[1], pair[0], lane);
    Pixels all_ = Pixels::base();
    for (uint j = 0u; j < w.entries; ++j) w.draw(w.record[w.first + j], all_);
    w.put<IDS>(pair[0], all_);
}
#endif

uint nthSetBit(uint w, uint k) {
    uint at = 0u;
    [ForceUnroll] for (uint half = 16u; half >= 1u; half >>= 1u) {
        const uint low = countbits(w & ((1u << half) - 1u));
        if (k >= low) {
            k -= low;
            w >>= half;
            at += half;
        }
    }
    return at;
}

// The record's complex pixels, compacted.
struct ComplexPixels {
    uint rows[8], before[8], total;
    __init(uint* record) {
        total = 0u;
        [ForceUnroll] for (uint k = 0u; k < 8u; ++k) {
            rows[k] = record[2u + k];
            before[k] = total;
            total += countbits(rows[k]);
        }
    }
    uint at(uint n) {
        uint r = 0u, in_ = rows[0], start = 0u;
        [ForceUnroll] for (uint k = 1u; k < 8u; ++k)
            if (n >= before[k]) {
                r = k;
                in_ = rows[k];
                start = before[k];
            }
        return 32u * r + nthSetBit(in_, n - start);
    }
};
uint pointBits(uint2 m) {
    uint bits = 0u;
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
        const uint s = (g.points >> (8u * k)) & 0xFFu;
        bits |= (((s >= 32u ? m.y : m.x) >> (s & 31u)) & 1u) << k;
    }
    return bits;
}

// A lane takes every 32nd of the tile's complex pixels.
void complexTile<let IDS : bool>(uint3 group, uint lane) {
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    let pair = g.tiles + g.list + 2u * (g.begin + slot);
    const uint tile = pair[0];
    const ComplexPixels pixels = ComplexPixels(g.words + pair[1]);
#ifdef COVERAGE2D_FOUND
    foundStart(lane);
    uint read = 0u, most = 0u, trips = 0u, batches = 0u;
#endif
    for (uint n = lane; n < pixels.total; n += 32u) {
        const uint q = pixels.at(n);
        const uint2 p = pixelOf(tile, q);
        if (!kCheck && !inside(p)) continue;
#ifdef COVERAGE2D_FAULT_COMPLEX_SKIPPED
        if (g.begin + slot == 0u && n == 0u) continue;
#endif
        Walk w = Walk(pair[1], q);
        Fragments f;
        f.reset(baseColor());
        Points at;
        at.reset();
#ifdef COVERAGE2D_FOUND
        uint here = 0u;
        ++batches;
#endif
        for (uint j = 0u; j < w.entries; ++j) {
#ifdef COVERAGE2D_FOUND
            ++trips;
#endif
            const uint entry = w.record[w.first + j];
            const uint hit = w.next(entry);
            if (hit == 0u) continue;
            let row = rowOf(entry);
            const Drawn d = drawnAt(row, p);
#if PAINTS
            const uint2 m = hit == 1u ? uint2(0xFFFFFFFFu, 0xFFFFFFFFu) : uint2(w.record[hit], w.record[hit + 1u]);
            {
                f.apply(m, d);
#else
            if (hit == 1u) {
                f.applyAll(d);
                at.cover(15u, d.keep, row);
            } else {
                const uint2 m = uint2(w.record[hit], w.record[hit + 1u]);
                f.apply(m, d);
#endif
                at.cover(pointBits(m), d.keep, row);
#ifdef COVERAGE2D_FOUND
                here += hit == 1u ? 0u : 2u;
#endif
            }
        }
        if (inside(p)) store<IDS>(tile, q, p, packY5(f.mean(), at.keep), at.entity, opaqueTile(w.record));
#ifdef COVERAGE2D_FOUND
        read += here;
        most = max(most, here);
#endif
    }
#ifdef COVERAGE2D_FOUND
    foundAdd(trips, read, most, batches);
    foundEnd(lane, tile, 4u);
#endif
}

#define COVERAGE2D_ENTRY(NAME, THREADS, BODY)                                           \
    [shader("compute")] [numthreads(THREADS, 1, 1)]                                     \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { BODY<false>(group, lane); } \
    [shader("compute")] [numthreads(THREADS, 1, 1)]                                     \
    void NAME##_ids(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { BODY<true>(group, lane); }

#if PAINTS && !defined(COVERAGE2D_FOUND)
COVERAGE2D_ENTRY(coverage_edged, 256 / kBlock, edgedBlocks)
#else
COVERAGE2D_ENTRY(coverage_edged, 256, edgedTile)
#endif
COVERAGE2D_ENTRY(coverage_complex, 32, complexTile)
#if PAINTS
#include "coverage2d_levels.slang"
#endif
