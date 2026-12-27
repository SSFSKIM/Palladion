// Light that is kept for places in the scene while a frame is made, so that what many rays meet is lit once for all of them. A
// place is a cell: a thing, the way that its side faces, and where on it, in steps as large as what asks can't tell apart. What
// is kept is what arrives there for a matte surface of white, and how much of it by each lamp: whoever reads it has the hit's own
// colour and gloss. Nothing of who asks, and nothing of another frame.
//
// In three turns, for any rays that say where they end:
//   mark     each ray's end leaves a CellStop at its ticket, a number of its own, and its ticket in its cells
//   light    the cells that are marked, by the CellStop with the least ticket of each, so that a frame is the same
//            whichever ray came first (the includer's: it has the lamps and the ways on)
//   read     by who comes to the same cell
// A cell's place in the table is a hash, and where others have that, the next of a row of its own; whoever comes first takes it, and one looks
// for a cell by its check along the same row, so that a frame is the same whoever was first. A table that is too full loses some: its
// count tells, and the frame is made again with more room.
#pragma once

struct CellStop {
    float3 at;
    uint normal, flat;  // octahedral, 16 bits an axis
    uint draw;
};
struct CellLight {
    uint check;   // whose it is; 0: nobody's
    uint light;   // a shared exponent's: over the cell's own colour, what a matte surface there sends
    uint lamps;   // 4 bits each of the first eight lamps: how much of its light arrives
    uint around;  // halves: how much of the sky is open there; and what of `light` comes from all round, and not from lamps
};
struct Cells {
    uint* marks;             // kCellsHead words, of which three are the lighting's dispatch, kCellsNew how many it has and kCellsAll how many places
                             // are taken; then by place the check that has it, by place its least ticket, inverted; and the new places
    CellLight* kept;         // or null, for one who only reads
    CellLight* before[4];    // others that were lit before, or null: what they have isn't lit again
    CellStop* stops;
    uint size;               // places, a power of 2
    uint had[4];             // of each of `before`
};
static const uint kCellsHead = 8u, kCellsNew = 3u, kCellsAll = 4u, kCellTries = 24u;

uint cellMix(uint a, uint b) {
    a = (a ^ b) * 0x9e3779b1u, a ^= a >> 15, a *= 0x85ebca77u, a ^= a >> 13, a *= 0xc2b2ae3du;
    return a ^ a >> 16;
}
struct CellAt { uint hash, check; };
uint cellPlace(uint size, CellAt c, uint k) { return c.hash + k * (c.check | 1u) & size - 1u; }
// `what`: whose the place is (met.slang's nameOf); `step`: as far as places may lie apart and be one, in metres. Two numbers `by` move the
// place within a step, so that no edge of a cell shows where many read.
CellAt cellAt(uint what, float3 normal, float3 at, float step, float2 by) {
    CellAt o;
    const int level = int(ceil(log2(max(step, 1e-6))));
    const float3 across = normalize(cross(normal, abs(normal.z) < .7 ? float3(0, 0, 1) : float3(1, 0, 0))), down = cross(normal, across);
    const float3 turned = normal + (across * (by.y - .5) + down * (by.x - .5)) * .25;
    const uint side = octahedral(normalize(turned), 3);
    const float wide = exp2(float(level));
    // No wall or floor that stands at a whole number of metres lies between two cells.
    const int3 cell = int3(floor((at + (across * (by.x - .5) + down * (by.y - .5)) * wide) / wide + float3(.3819, .3643, .3517)));
    uint h = cellMix(what, asuint(cell.x));
    h = cellMix(h, asuint(cell.y)), h = cellMix(h, asuint(cell.z)), h = cellMix(h, uint(level + 64) << 8 | side);
    o.hash = h;
    o.check = cellMix(h, 0x27d4eb2fu ^ asuint(cell.x) ^ asuint(cell.z) << 8) | 1u;
    return o;
}
extension Cells {
    bool read(CellAt c, out CellLight l) {
        l = (CellLight)0;
        for (uint n = 0u; n < 5u; ++n) {
            CellLight* from = n == 0u ? kept : before[n - 1u];
            if (uint64_t(from) == 0u) continue;
            for (uint k = 0u; k < kCellTries; ++k) {
                l = from[cellPlace(n == 0u ? size : had[n - 1u], c, k)];
                if (l.check == c.check) return true;
                if (l.check == 0u) break;
            }
        }
        return false;
    }
    void mark(CellAt c, uint ticket, CellStop s) {
        CellLight has;
        if (read(c, has)) return;  // it has its light from an earlier turn
        stops[ticket] = s;
        for (uint k = 0u; k < kCellTries; ++k) {
            const uint place = cellPlace(size, c, k);
            uint was = marks[kCellsHead + place];
            if (was == 0u) InterlockedCompareExchange(marks[kCellsHead + place], 0u, c.check, was);
            if (was != 0u && was != c.check) continue;
            InterlockedMax(marks[kCellsHead + size + place], ~ticket);
            if (was == 0u) {
                uint n, all;
                InterlockedAdd(marks[kCellsNew], 1u, n);
                InterlockedAdd(marks[kCellsAll], 1u, all);
                marks[kCellsHead + 2u * size + n] = place;
                InterlockedMax(marks[0], n / 64u + 1u);
            }
            return;
        }
        InterlockedAdd(marks[kCellsAll], 1u);
    }
    // The `i`th new place, whose it is, and the CellStop that it is lit by.
    bool marked(uint i, out uint place, out uint check, out CellStop s) {
        place = check = 0u, s = (CellStop)0;
        if (i >= min(marks[kCellsNew], size)) return false;
        place = marks[kCellsHead + 2u * size + i], check = marks[kCellsHead + place], s = stops[~marks[kCellsHead + size + place]];
        return true;
    }
}
