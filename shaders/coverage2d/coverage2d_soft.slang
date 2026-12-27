// The blurred pictures that a frame draws for itself (drawn_soft.h): from the overlay that the front passes drew of a
// content, a pixel a cell (C_CELLS), its two passes, one along the rows and one down the columns, each a mean of 23 cells.
// Integers all through, as soft.cpp's `blurred` has them, so the cells are the CPU's.
//   softAlong   the overlay to `mid`, a word a cell for an alpha, two for a colour
//   softAcross  `mid` to `out`, the cells as paint_layout.h has them
#include "overlay_record.slang"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/bin_layout.h"

#define TAPS 11
struct Soft {
    uint4* pixels;
    uint4* tiles;
    uint* mid;
    uint* out;
    uint* report;  // the front passes': once they have failed, what the overlay says is not to be followed
    uint width, height;
    uint colour;   // 0: an alpha alone
    uint pad;
    uint weights[TAPS + 1];  // the middle's, then one side's, 2^-16
};
[[vk::push_constant]] ConstantBuffer<Soft> g;

static const uint kAcross = 2u, kDown = 32u;
groupshared uint2 sRow[64u + 2u * TAPS];
groupshared uint2 sColumns[kAcross * (kDown + 2u * TAPS)];
groupshared uint sAlpha[64];

uint4 wide(uint2 c) { return uint4(c.x & 0xFFFFu, c.x >> 16, c.y & 0xFFFFu, c.y >> 16); }
uint2 narrow(uint4 c) { return uint2(c.x | (c.y << 16), c.z | (c.w << 16)); }

uint2 drawnAt(int x, uint y) {
    if (x < 0 || x >= int(g.width)) return uint2(0u);
    const uint2 at = uint2(uint(x), y), t = at / OVERLAY_TILE, in = at % OVERLAY_TILE;
    const uint4 r = g.tiles[t.y * ((g.width + OVERLAY_TILE - 1u) / OVERLAY_TILE) + t.x];
    if (r.w != 0u || r.x < OVERLAY_OPAQUE) return r.xy;
    const uint q = in.y * OVERLAY_TILE + in.x;
    return r.x == OVERLAY_OPAQUE ? ((uint2*)(g.pixels + r.y))[q] : g.pixels[r.y + q].xy;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void softAlong(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint y = group.y, from = 64u * group.x;
    uint failed = 0u;
    [ForceUnroll] for (uint i = K_ERROR; i < K_PAIRS; ++i) failed |= g.report[i];
    for (uint i = lane; i < 64u + 2u * TAPS; i += 64u) sRow[i] = failed != 0u ? uint2(0u) : drawnAt(int(from + i) - TAPS, y);
    GroupMemoryBarrierWithGroupSync();
    const uint x = from + lane;
    if (x >= g.width) return;
    uint4 sum = 32768u + wide(sRow[lane + TAPS]) * g.weights[0];
    for (uint n = 1u; n <= TAPS; ++n) sum += (wide(sRow[lane + TAPS - n]) + wide(sRow[lane + TAPS + n])) * g.weights[n];
    const uint2 c = narrow(sum >> 16);
    const uint at = y * g.width + x;
    if (g.colour != 0u) ((uint2*)g.mid)[at] = c;
    else g.mid[at] = c.y >> 16;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void softAcross(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 from = uint2(kAcross * group.x, kDown * group.y);
    for (uint i = lane; i < kAcross * (kDown + 2u * TAPS); i += 64u) {
        const uint x = from.x + i % kAcross;
        const int y = int(from.y + i / kAcross) - TAPS;
        uint2 c = uint2(0u);
        if (x < g.width && y >= 0 && y < int(g.height)) {
            const uint at = uint(y) * g.width + x;
            c = g.colour != 0u ? ((uint2*)g.mid)[at] : uint2(0u, g.mid[at] << 16);
        }
        sColumns[i] = c;
    }
    GroupMemoryBarrierWithGroupSync();
    const uint middle = lane + kAcross * TAPS;
    uint4 sum = 32768u + wide(sColumns[middle]) * g.weights[0];
    for (uint n = 1u; n <= TAPS; ++n) sum += (wide(sColumns[middle - kAcross * n]) + wide(sColumns[middle + kAcross * n])) * g.weights[n];
    sum >>= 16;
    sAlpha[lane] = sum.w;
    GroupMemoryBarrierWithGroupSync();
    const uint2 at = from + uint2(lane % kAcross, lane / kAcross);
    if (at.x >= g.width || at.y >= g.height) return;
    if (g.colour != 0u) ((uint2*)g.out)[at.y * g.width + at.x] = narrow(sum);
    else if (lane % kAcross == 0u) g.out[at.y * ((g.width + 1u) / 2u) + at.x / 2u] = sAlpha[lane] | (sAlpha[lane + 1u] << 16);
}
