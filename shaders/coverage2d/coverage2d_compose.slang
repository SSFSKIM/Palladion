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
//
// LOOKS: the pixels alone, for who names their entries and covers itself and has a `g` of its own (coverage2d_looks.slang).
import palladion.gpu.push;
#include "coverage2d_paint.slang"
#include "overlay_record.slang"
#include "coverage2d_parts.slang"

#ifndef LOOKS
struct Compose {
    uint* tiles;
    uint* words;
    uint* paints;    // the paint table
    uint4* pixels;   // the overlay's: a stored tile's 256 places are together (an opaque one's, by halves)
    uint4* records;  // the overlay's: one a tile
    uint4* places;   // the pictures' (coverage2d_places.slang)
    uint* found;     // the check build: eight words a tile
    uint width;
    uint height;
    uint begin;      // the chunk's first tile, in its list
    uint count;      // and how many
    uint list;       // the list's first word in `tiles` (flat: of the flat pairs)
    uint values;     // first word of the flat tiles' values; in the front passes, whose records have them, which part of the list
                     // is drawn (coverage2d_parts.slang)
    uint empties;    // tiles of the empty list, the first of the records' and the flat ids'
    uint flats;      // tiles of the flat list, which come next
    uint edged;      // the edged list's first word: its tiles are the records' last. 0 in the front passes, whose lists have
                     // not counted them: there `flats` is how many tiles across are drawn, 0 where all are, and `empties`
                     // the first of them, x | y << 16
    uint points;     // the four 3D positions' samples, a byte each
    uint columns;    // groups in a row of the dispatch
    uint base;       // 1 + the row that the draws lie on; 0: on nothing. With PAINTS, whose kernels write the ids or not as
                     // this says and are made once, the highest bit is that they do,
                     // the next that colours are held lower than their alphas (paint_layout.h, ABOVE_BITS), and the next that
                     // no paint is taken from a few of its points (coverage2d_lean.slang)
    uint ends;       // the groups' ends' first word in `paints`
    uint one;        // of the levels' kernels, not 0: the list's tiles have one value each, which goes to `records`, 256 tiles
                     // a group; and this is the word of `tiles` that says how many
    [MayBeNull] uint64_t* products;  // of a step that reads kept layers: where each of them is, for a row of PAINT_LAYER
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
// A producer may put a stored tile's pixels anywhere. These lie together, in
// the tiles' order (streams.h, `stored`); the front passes' where all tiles in
// order would put them.
uint placeOf(uint tile) {
    if (g.edged == 0u) {
        if (g.flats == 0u) return 256u * tile;
        const uint across = columns();  // C_WINDOW's
        return 256u * ((tile / across - (g.empties >> 16)) * g.flats + tile % across - (g.empties & 0xFFFFu));
    }
    const uint tiles = columns() * ((g.height + 15u) / 16u);
    // One index: a pointer less a uint is a pointer plus nearly 2^32.
    const uint stored = g.edged - 2u * ((tiles + 31u) / 32u - tile / 32u);
    return 256u * (g.tiles[stored + 1u] + countbits(g.tiles[stored] & ((1u << (tile & 31u)) - 1u)));
}
// Whether all of an edged tile is opaque, which its record says: it begins at the last draw that hides all below.
bool opaqueTile(uint* record) {
    return PAINTS != 0 && (based() || (record[(record[1] & 1u) != 0u ? 10u : 2u] >> 30) == 1u);
}
void store<let IDS : bool>(uint tile, uint q, uint2 p, uint4 y5, uint entity, bool opaque) {
    if (opaque) ((uint2*)(g.pixels + placeOf(tile)))[q] = y5.xy;
    else g.pixels[placeOf(tile) + q] = y5;
    if (IDS && (PAINTS == 0 || (g.base >> 31) != 0u)) storeId(p, entity);
}

#endif

Row rowOf(uint entry) {
    uint4* at = (uint4*)g.paints + PAINT_WORDS / 4 * (entry & 0x3FFFFFFFu);
    return Row(at[0], at[1]);
}
Drawn drawnAt<let RARE : bool, let DRAWN : bool, let GROWN : bool>(Row row, uint2 pixel) { return drawnBy<RARE, DRAWN, GROWN>(g.paints, g.places, g.products, row, pixel); }
// Where what isn't one colour shows nothing it is not picked. One with alphas of its own at the four positions may show
// something there.
bool unseen(Row row, Drawn d) {
#if PAINTS
    const uint what = row.what(), kind = what & 15u;
    return all(d.color == 0u) && kind != PAINT_SOLID && !(kind == PAINT_PICTURE && (what & (PICTURE_POINTS | PAINT_EDGE)) == PICTURE_POINTS);
#else
    return false;
#endif
}
bool based() { return PAINTS != 0 && (g.base & 0x0FFFFFFFu) != 0u; }
uint4 recordOf(uint4 c, float4 keep) {
    if (PAINTS != 0 && (g.base & COMPOSE_CELLS) != 0u) return packCells(c);
    return packY5(PAINTS != 0 && (g.base & COMPOSE_ABOVE) != 0u ? uint4(c.xyz << ABOVE_BITS, c.w) : c, keep);
}
uint4 baseColor() {
    if (!based()) return uint4(0u);
    return rowOf((g.base & 0x0FFFFFFFu) - 1u).color;
}

// What the draws so far leave at the four 3D positions, and the last draw
// over any of them: a line thinner than a pixel is not over each.
struct Points {
    float4 keep;
    uint entity;
    [mutating] void reset() {
        keep = float4(based() ? 0.0f : 1.0f);
        entity = 0u;
    }
    [mutating] void cover(uint bits, float4 k, Row row) {
        if (bits != 0u) entity = row.entity();
        if ((bits & 1u) != 0u) keep.x *= k.x;
        if ((bits & 2u) != 0u) keep.y *= k.y;
        if ((bits & 4u) != 0u) keep.z *= k.z;
        if ((bits & 8u) != 0u) keep.w *= k.w;
    }
};

// A tile's entries as a pixel goes over them, the lowest first. Who takes a tile names its own to the bodies below, so that they are
// one source whatever a cover comes from; Walk is that of a record.
interface IWalk {
    uint count();
    uint entryAt(uint j);
    // Whether an entry that is a draw covers the pixel. 0: not. 1: wholly. Else what names its cover to the two below.
    [mutating] uint next(uint entry);
    uint coverOf(uint hit);  // the area in 2^-16 | the four positions << 17
    uint2 maskOf(uint hit);  // of a complex pixel, the 64 samples
    Row row(uint entry);
};

#ifndef LOOKS
// A record as one pixel walks it. An edged entry covers the pixel wholly,
// not at all, or by a payload.
struct Walk : IWalk {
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
    uint count() { return entries; }
    uint entryAt(uint j) { return record[first + j]; }
    uint coverOf(uint hit) { return record[hit]; }
    uint2 maskOf(uint hit) { return uint2(record[hit], record[hit + 1u]); }
    Row row(uint entry) { return rowOf(entry); }

    // The payload's word in the record.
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

// Of the front passes' lists, whose dispatches are one row.
bool elsewhere(uint3 group) { return PAINTS != 0 && g.edged == 0u && elsewhere(g.values, group.x); }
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
        return Flat(g.tiles[i], based() ? recordOf(base, float4(0.0f)) : uint4(0u), 0u);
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
    if (i == 0u) f.y5.x ^= 4u;  // more than the one unit that the comparison allows KosmicKrisp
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
#endif

#ifdef COVERAGE2D_FOUND
static uint tTrips = 0u, tRead = 0u;  // of a lane: entries gone over, and those of them with a payload
#endif

// The colour of a pixel that no two edges cross, and what is left at its positions.
struct Shown {
    uint4 color;
    Points at;
};
Shown edgedPixel<W : IWalk>(inout W w, uint2 p) {
    Shown s;
    s.color = baseColor();
    s.at.reset();
    for (uint j = 0u; j < w.count(); ++j) {
#ifdef COVERAGE2D_FOUND
        ++tTrips;
#endif
        const uint entry = w.entryAt(j);
        const uint hit = w.next(entry);
        if (hit == 0u) continue;
#ifdef COVERAGE2D_FOUND
        if (hit != 1u) ++tRead;
#endif
        let row = w.row(entry);
        const Drawn d = drawnAt<false, false, false>(row, p);
        if (unseen(row, d)) continue;
#if PAINTS
        const uint v = hit == 1u ? 65536u | (15u << 17) : w.coverOf(hit);
#ifdef LIGHT
        s.color = mixedLight(s.color, blend<false>(d.mode, s.color, d.color), v & 0x1FFFFu);
#else
        s.color = blend<false>(d.mode, s.color, scaled(d.color, v & 0x1FFFFu));
#endif
        s.at.cover(v >> 17, d.keep, row);
#else
        if (hit == 1u) {
            s.color = blend<false>(d.mode, s.color, d.color);
            s.at.cover(15u, d.keep, row);
        } else {
            const uint v = w.coverOf(hit);
            s.color = blend<false>(d.mode, s.color, scaled(d.color, v & 0x1FFFFu));
            s.at.cover(v >> 17, d.keep, row);
        }
#endif
    }
    return s;
}

#ifndef LOOKS
void edgedTile<let IDS : bool>(uint3 group, uint q) {
    if (elsewhere(group)) return;
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    let pair = g.tiles + g.list + 2u * (g.begin + slot);
    const uint tile = pair[0];
    const uint2 p = pixelOf(tile, q);
    Walk w = Walk(pair[1], q);
#ifdef COVERAGE2D_FOUND
    foundStart(q);
#endif
    if (!w.isComplex() && (kCheck || inside(p))) {
        const Shown s = edgedPixel(w, p);
        if (inside(p)) store<IDS>(tile, q, p, recordOf(s.color, s.at.keep), s.at.entity, opaqueTile(w.record));
    }
#ifdef COVERAGE2D_FOUND
    foundAdd(tTrips, tRead, tRead, 0u);
    foundEnd(q, tile, 0u);
    // A tile with no complex pixel is in no later pass, which would write these.
    uint any = 0u;
    if ((w.record[1] & 1u) != 0u) [ForceUnroll] for (uint k = 0u; k < 8u; ++k) any |= w.record[2u + k];
    if (any == 0u && q < 4u) g.found[8u * tile + 4u + q] = 0u;
#endif
}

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
    // Those of a tile's group `z`, 32: a tile of many would hold up the pass alone. The check build has one group count for all.
    uint2 part(uint z) {
        if (kCheck) return uint2(0u, z == 0u ? total : 0u);
        return uint2(32u * z, min(total, 32u * z + 32u));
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
#endif
uint pointBits(uint2 m) {
    uint bits = 0u;
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
        const uint s = (g.points >> (8u * k)) & 0xFFu;
        bits |= (((s >= 32u ? m.y : m.x) >> (s & 31u)) & 1u) << k;
    }
    return bits;
}

// The same of a pixel that several edges cross.
Shown complexPixel<W : IWalk>(inout W w, uint2 p) {
    Shown s;
    Fragments f;
    f.reset(baseColor());
    s.at.reset();
    for (uint j = 0u; j < w.count(); ++j) {
#ifdef COVERAGE2D_FOUND
        ++tTrips;
#endif
        const uint entry = w.entryAt(j);
        const uint hit = w.next(entry);
        if (hit == 0u) continue;
#ifdef COVERAGE2D_FOUND
        tRead += hit == 1u ? 0u : 2u;
#endif
        let row = w.row(entry);
        const Drawn d = drawnAt<false, false, false>(row, p);
        if (unseen(row, d)) continue;
#if PAINTS
        const uint2 m = hit == 1u ? uint2(0xFFFFFFFFu, 0xFFFFFFFFu) : w.maskOf(hit);
        f.apply<false>(m, d);
        s.at.cover(pointBits(m), d.keep, row);
#else
        if (hit == 1u) {
            f.applyAll<false>(d);
            s.at.cover(15u, d.keep, row);
        } else {
            const uint2 m = w.maskOf(hit);
            f.apply<false>(m, d);
            s.at.cover(pointBits(m), d.keep, row);
        }
#endif
    }
    s.color = meanOf(f);
    return s;
}

#ifndef LOOKS
// A lane takes every 32nd of the tile's complex pixels.
void complexTile<let IDS : bool>(uint3 group, uint lane) {
    if (elsewhere(group)) return;
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    let pair = g.tiles + g.list + 2u * (g.begin + slot);
    const uint tile = pair[0];
    const ComplexPixels pixels = ComplexPixels(g.words + pair[1]);
    const uint2 part = pixels.part(group.z);
    if (part.x >= part.y) return;
#ifdef COVERAGE2D_FOUND
    foundStart(lane);
    uint read = 0u, most = 0u, batches = 0u;
#endif
    for (uint n = part.x + lane; n < part.y; n += 32u) {
        const uint q = pixels.at(n);
        const uint2 p = pixelOf(tile, q);
        if (!kCheck && !inside(p)) continue;
#ifdef COVERAGE2D_FAULT_COMPLEX_SKIPPED
        if (g.begin + slot == 0u && n == 0u) continue;
#endif
        Walk w = Walk(pair[1], q);
        const Shown s = complexPixel(w, p);
        if (inside(p)) store<IDS>(tile, q, p, recordOf(s.color, s.at.keep), s.at.entity, opaqueTile(w.record));
#ifdef COVERAGE2D_FOUND
        ++batches;
        read += tRead;
        most = max(most, tRead);
        tRead = 0u;
#endif
    }
#ifdef COVERAGE2D_FOUND
    foundAdd(tTrips, read, most, batches);
    foundEnd(lane, tile, 4u);
#endif
}

#define COVERAGE2D_ENTRY(NAME, THREADS, BODY)                                           \
    [shader("compute")] [numthreads(THREADS, 1, 1)]                                     \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { BODY<false>(group, lane); } \
    [shader("compute")] [numthreads(THREADS, 1, 1)]                                     \
    void NAME##_ids(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { BODY<true>(group, lane); }

COVERAGE2D_ENTRY(coverage_edged, 256, edgedTile)
COVERAGE2D_ENTRY(coverage_complex, 32, complexTile)
#endif
#if PAINTS
#include "coverage2d_levels.slang"
#endif
