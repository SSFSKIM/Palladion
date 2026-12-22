// The composite of a one-step exposure in the place of a stored picture: each texel of the output kinds' arithmetic
// (output_codes.slang) is composed where it is used (shaders/regions/compose_step.slang), so the picture's 16 bytes a
// texel are neither written nor read back. The picture is held in binary32 in both, so the bytes are the same.
//
// The including kernel declares its push block `g`: compose_step.slang's fields, the view's (samples, records, ow, s,
// edge), `uint4* overlay`, and two words of packed halves: `extent`, the picture's width and height, and `chunk`, the
// first row pair (or row) and how many.
#include "views.slang"
#include "../regions/compose_step.slang"
#include "output_codes.slang"

uint low(uint v) { return v & 0xffffu; }
uint high(uint v) { return v >> 16; }
uint2 source() { return uint2(low(g.extent), high(g.extent)); }
uint2 even() { return (source() + 1u) & ~1u; }

struct Composed : IPicture {
    float3 linearAt(uint2 xy) {
        uint4 overlay = uint4(0u);
        if ((g.flags & HAS_OVERLAY) != 0u) overlay = g.overlay[xy.y * low(g.extent) + xy.x];
        const View view = { g.samples, g.records, g.flags & HAS_VIEW, g.ow, g.s, g.edge };
        return oneStep(view, xy, overlay);
    }
};
