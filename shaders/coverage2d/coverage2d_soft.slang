// The blurred pictures that a frame draws for itself (drawn_soft.h): from the overlay that the front passes drew of a
// content, a pixel a cell (C_CELLS), the two passes of each picture that is made of it. Integers all through, as soft.cpp's
// `taken` and `blurred` have them, so the cells are the CPU's.
//   softAlong   the overlay to a pass's result, a word a cell for an alpha, two for a colour: a mean along the rows
//   softAcross  that to the cells as paint_layout.h has them: one down the columns
//   softFirst, softSecond  the same for a few taps that lie anywhere, of a picture on the frame's own pixels
#include "overlay_record.slang"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/bin_layout.h"

#define TAPS 16
struct Soft {
    uint4* pixels;
    uint4* tiles;
    uint* from;  // of the first pass the front passes' report: once they have failed, what the overlay says is not to be followed
    uint* to;
    uint width, height;
    int2 at;       // the picture's first cell in the drawing
    uint across;   // the drawing's width
    uint how;      // SOFT_*
    uint taps[TAPS + 1];  // the middle's weight, 2^-16, then one side's; or SOFT_TAPs
    uint down;     // the drawing's height
};
[[vk::push_constant]] ConstantBuffer<Soft> g;

static const uint kAcross = 2u, kDown = 32u;
groupshared uint2 sRow[64u + 2u * TAPS];
groupshared uint2 sColumns[kAcross * (kDown + 2u * TAPS)];
groupshared uint sAlpha[64];

uint4 wide(uint2 c) { return uint4(c.x & 0xFFFFu, c.x >> 16, c.y & 0xFFFFu, c.y >> 16); }
uint2 narrow(uint4 c) { return uint2(c.x | (c.y << 16), c.z | (c.w << 16)); }

uint2 drawn(uint2 at) {
    const uint2 t = at / OVERLAY_TILE, in = at % OVERLAY_TILE;
    const uint4 r = g.tiles[t.y * ((g.across + OVERLAY_TILE - 1u) / OVERLAY_TILE) + t.x];
    if (r.w != 0u || r.x < OVERLAY_OPAQUE) return r.xy;
    const uint q = in.y * OVERLAY_TILE + in.x;
    return r.x == OVERLAY_OPAQUE ? ((uint2*)(g.pixels + r.y))[q] : g.pixels[r.y + q].xy;
}
// A cell of the picture before its blur: of what the drawing has of it, with nothing beside that.
uint2 drawnAt(int x, int y) {
    if (x < 0 || x >= int(g.width) || y < 0 || y >= int(g.height)) return uint2(0u);
    const uint halvings = (g.how >> SOFT_HALVINGS) & 7u;
    const int2 all_ = int2(int(g.across), int(g.down)), from = g.at + int2(x, y) * (1 << halvings), end = min(from + (1 << halvings), all_), first = max(from, int2(0));
    if (first.x >= end.x || first.y >= end.y) return uint2(0u);
    if (halvings == 0u) return drawn(uint2(from));
    uint4 sum = uint4((1u << (2u * halvings)) >> 1);
    const uint across = uint(end.x - first.x), count = across * uint(end.y - first.y);
    [loop] for (uint i = 0u; i < count; ++i) sum += wide(drawn(uint2(first) + uint2(i % across, i / across)));
    return narrow(sum >> (2u * halvings));
}
bool failed() {
    uint any = 0u;
    [ForceUnroll] for (uint i = K_ERROR; i < K_PAIRS; ++i) any |= g.from[i];
    return any != 0u;
}
void putHalf(uint2 at, uint2 c) {
    const uint i = at.y * g.width + at.x;
    if ((g.how & SOFT_COLOUR) != 0u) ((uint2*)g.to)[i] = c;
    else g.to[i] = c.y >> 16;
}
uint2 halfAt(int x, int y) {
    if (x < 0 || x >= int(g.width) || y < 0 || y >= int(g.height)) return uint2(0u);
    const uint i = uint(y) * g.width + uint(x);
    return (g.how & SOFT_COLOUR) != 0u ? ((uint2*)g.from)[i] : uint2(0u, g.from[i] << 16);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void softAlong(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint y = group.y, from = 64u * group.x;
    const bool none = failed();
    for (uint i = lane; i < 64u + 2u * TAPS; i += 64u) sRow[i] = none ? uint2(0u) : drawnAt(int(from + i) - TAPS, int(y));
    GroupMemoryBarrierWithGroupSync();
    const uint x = from + lane;
    if (x >= g.width) return;
    uint4 sum = 32768u + wide(sRow[lane + TAPS]) * g.taps[0];
    for (uint n = 1u; n <= TAPS; ++n) sum += (wide(sRow[lane + TAPS - n]) + wide(sRow[lane + TAPS + n])) * g.taps[n];
    putHalf(uint2(x, y), narrow(sum >> 16));
}

// Of a pass of taps that lie anywhere, at the cell (x, y): FIRST, of the drawing, else of what the first one made.
uint4 mean<let FIRST : bool>(int2 at) {
    uint4 sum = 32768u + wide(FIRST ? drawnAt(at.x, at.y) : halfAt(at.x, at.y)) * g.taps[0];
    const uint taps = g.how >> SOFT_TAPS;
    for (uint n = 1u; n <= taps; ++n) {
        const uint t = g.taps[n];
        const int2 by = int2(int((t >> 17) & 63u) - 32, int(t >> 23) - 32), a = at - by, b = at + by;
        const uint4 two = FIRST ? wide(drawnAt(a.x, a.y)) + wide(drawnAt(b.x, b.y)) : wide(halfAt(a.x, a.y)) + wide(halfAt(b.x, b.y));
        sum += two * (t & 0x1FFFFu);
    }
    return sum >> 16;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void softFirst(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.width || id.y >= g.height) return;
    putHalf(id.xy, failed() ? uint2(0u) : narrow(mean<true>(int2(id.xy))));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void softSecond(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    const bool within = id.x < g.width && id.y < g.height;
    const uint4 c = within ? mean<false>(int2(id.xy)) : uint4(0u);
    sAlpha[lane] = c.w;
    GroupMemoryBarrierWithGroupSync();
    if (!within) return;
    if ((g.how & SOFT_COLOUR) != 0u) ((uint2*)g.to)[id.y * g.width + id.x] = narrow(c);
    else if (id.x % 2u == 0u) g.to[id.y * ((g.width + 1u) / 2u) + id.x / 2u] = sAlpha[lane] | (sAlpha[lane + 1u] << 16);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void softAcross(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 from = uint2(kAcross * group.x, kDown * group.y);
    for (uint i = lane; i < kAcross * (kDown + 2u * TAPS); i += 64u) {
        const uint x = from.x + i % kAcross;
        const int y = int(from.y + i / kAcross) - TAPS;
        sColumns[i] = halfAt(int(x), y);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint middle = lane + kAcross * TAPS;
    uint4 sum = 32768u + wide(sColumns[middle]) * g.taps[0];
    for (uint n = 1u; n <= TAPS; ++n) sum += (wide(sColumns[middle - kAcross * n]) + wide(sColumns[middle + kAcross * n])) * g.taps[n];
    sum >>= 16;
    sAlpha[lane] = sum.w;
    GroupMemoryBarrierWithGroupSync();
    const uint2 at = from + uint2(lane % kAcross, lane / kAcross);
    if (at.x >= g.width || at.y >= g.height) return;
    if ((g.how & SOFT_COLOUR) != 0u) ((uint2*)g.to)[at.y * g.width + at.x] = narrow(sum);
    else if (lane % kAcross == 0u) g.to[at.y * ((g.width + 1u) / 2u) + at.x / 2u] = sAlpha[lane] | (sAlpha[lane + 1u] << 16);
}
