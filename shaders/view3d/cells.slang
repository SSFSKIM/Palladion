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
// A cell's place in the table is a hash. Two that fall on one place are one too many, and the loser reads the next larger cell,
// which is marked beside each; there may be none either, which `read` says.
#pragma once

struct CellStop {
    float3 at;
    uint normal, flat;  // octahedral, 16 bits an axis
    uint draw;
    uint checks[2];     // of its two cells
};
struct CellLight {
    uint check;   // whose it is; 0: nobody's
    uint light;   // a shared exponent's: over the cell's own colour, what a matte surface there sends
    uint lamps;   // 4 bits each of the first eight lamps: how much of its light arrives
    uint around;  // halves: how much of the sky is open there; and what of `light` comes from all round, and not from lamps
};
struct Cells {
    uint* marks;      // the lighting's dispatch and its count, 8 words; by place a ticket, or 0; and the marked places
    CellLight* kept;
    CellStop* stops;
    uint size;        // places, a power of 2
};
static const uint kCellsHead = 8u, kCellsCount = 3u, kTickets = 1u << 22;

uint cellMix(uint a, uint b) {
    a = (a ^ b) * 0x9e3779b1u, a ^= a >> 15, a *= 0x85ebca77u, a ^= a >> 13, a *= 0xc2b2ae3du;
    return a ^ a >> 16;
}
struct CellAt {
    uint place[2], check[2];  // the one for the step, and one of four times that
};
// `what`: whose the place is (met.slang's nameOf); `step`: as far as places may lie apart and be one, in metres. Two numbers `by` move the
// place within a step, so that no edge of a cell shows where many read.
CellAt cellAt(uint size, uint what, float3 normal, float3 at, float step, float2 by) {
    CellAt o;
    const int level = int(ceil(log2(max(step, 1e-6))));
    const float3 across = normalize(cross(normal, abs(normal.z) < .7 ? float3(0, 0, 1) : float3(1, 0, 0))), down = cross(normal, across);
    const float3 turned = normal + (across * (by.y - .5) + down * (by.x - .5)) * .25;
    const uint side = octahedral(normalize(turned), 3);
    for (uint k = 0u; k < 2u; ++k) {
        const float wide = exp2(float(level + 2 * int(k)));
        // No wall or floor that stands at a whole number of metres lies between two cells.
        const int3 cell = int3(floor((at + (across * (by.x - .5) + down * (by.y - .5)) * wide) / wide + float3(.3819, .3643, .3517)));
        uint h = cellMix(what, asuint(cell.x));
        h = cellMix(h, asuint(cell.y)), h = cellMix(h, asuint(cell.z)), h = cellMix(h, uint(level + 64) << 8 | side << 1 | k);
        o.place[k] = h & (size - 1u), o.check[k] = cellMix(h, 0x27d4eb2fu ^ asuint(cell.x) ^ asuint(cell.z) << 8) | 1u;
    }
    return o;
}
extension Cells {
    void mark(CellAt c, uint ticket, CellStop s) {
        if (ticket >= kTickets) return;
        bool some = false;
        for (uint k = 0u; k < 2u; ++k) {
            if (kept[c.place[k]].check == c.check[k]) continue;  // it has its light from an earlier turn
            InterlockedMax(marks[kCellsHead + c.place[k]], ~((c.check[k] >> 23) << 23 | ticket << 1 | k));
            some = true;
        }
        if (some) s.checks[0] = c.check[0], s.checks[1] = c.check[1], stops[ticket] = s;
    }
    // Of the `place`th that is marked: its CellStop, and which of the two cells of that it is.
    CellStop marked(uint place, out uint check) {
        const uint word = ~marks[kCellsHead + place];
        const CellStop s = stops[word >> 1 & (kTickets - 1u)];
        check = s.checks[word & 1u];
        return s;
    }
    bool read(CellAt c, out CellLight l) {
        l = kept[c.place[0]];
        if (l.check == c.check[0]) return true;
        l = kept[c.place[1]];
        return l.check == c.check[1];
    }
    // Lists the marked places for the lighting's dispatch of 64 a group.
    void list(uint place) {
        if (place == 0u) marks[1] = marks[2] = 1u;
        if (marks[kCellsHead + place] == 0u) return;
        uint n;
        InterlockedAdd(marks[kCellsCount], 1u, n);
        marks[kCellsHead + size + n] = place;
        InterlockedMax(marks[0], n / 64u + 1u);
    }
}
