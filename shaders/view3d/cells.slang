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
// A cell has kCellPlaces places in the table, by as many hashes, and is kept in the first of them that no other has. Where all are taken, `read`
// says that there is none.
#pragma once

struct CellStop {
    float3 at;
    uint normal, flat;  // octahedral, 16 bits an axis
    uint draw;
    uint check, hash;   // of its cell
};
struct CellLight {
    uint check;   // whose it is; 0: nobody's
    uint light;   // a shared exponent's: over the cell's own colour, what a matte surface there sends
    uint lamps;   // 4 bits each of the first eight lamps: how much of its light arrives
    uint around;  // halves: how much of the sky is open there; and what of `light` comes from all round, and not from lamps
};
struct Cells {
    uint* marks;      // the lighting's dispatch and its count, 8 words; by place a ticket, or 0; and the marked places
    CellLight* kept;         // or null, for one who only reads
    CellLight* before[4];    // others that were lit before, or null: what they have isn't lit again
    CellStop* stops;
    uint size;        // places, a power of 2
    uint had;         // of each of `before`
};
static const uint kCellsHead = 8u, kCellsCount = 3u, kTickets = 1u << 24, kCellPlaces = 3u;

uint cellMix(uint a, uint b) {
    a = (a ^ b) * 0x9e3779b1u, a ^= a >> 15, a *= 0x85ebca77u, a ^= a >> 13, a *= 0xc2b2ae3du;
    return a ^ a >> 16;
}
struct CellAt { uint hash, check; };
uint cellPlace(uint size, uint hash, uint k) { return (k == 0u ? hash : cellMix(hash, 0x9e3779b9u * k)) & (size - 1u); }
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
    void mark(CellAt c, uint ticket, CellStop s) {
        if (ticket >= kTickets) return;
        CellLight had;
        if (read(c, had)) return;
        for (uint k = 0u; k < kCellPlaces; ++k) InterlockedMax(marks[kCellsHead + cellPlace(size, c.hash, k)], ~((c.check >> 26) << 26 | ticket << 2 | k));
        s.check = c.check, s.hash = c.hash, stops[ticket] = s;
    }
    // Of the `place`th that is marked: the Stop that it is lit by.
    CellStop marked(uint place) { return stops[~marks[kCellsHead + place] >> 2 & (kTickets - 1u)]; }
    bool read(CellAt c, out CellLight l) {
        l = (CellLight)0;
        for (uint n = 0u; n < 5u; ++n) {
            CellLight* from = n == 0u ? kept : before[n - 1u];
            if (uint64_t(from) == 0u) continue;
            for (uint k = 0u; k < kCellPlaces; ++k) {
                l = from[cellPlace(n == 0u ? size : had, c.hash, k)];
                if (l.check == c.check) return true;
            }
        }
        return false;
    }
    // Lists the marked places for the lighting's dispatch of 64 a group.
    void list(uint place) {
        if (place == 0u) marks[1] = marks[2] = 1u;
        const uint word = marks[kCellsHead + place];
        if (word == 0u) return;
        if ((~word & 3u) != 0u) {  // another place of one that has an earlier one
            const CellStop s = marked(place);
            for (uint k = 0u; k < (~word & 3u); ++k)
                if (marked(cellPlace(size, s.hash, k)).check == s.check) return;
        }
        uint n;
        InterlockedAdd(marks[kCellsCount], 1u, n);
        marks[kCellsHead + size + n] = place;
        InterlockedMax(marks[0], n / 64u + 1u);
    }
}
