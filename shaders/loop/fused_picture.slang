// The composite of a one-step exposure in the place of a stored picture: each texel of the output kinds' arithmetic
// (output_codes.slang) is composed where it is used (shaders/regions/compose_step.slang), so the picture's 16 bytes a
// texel are neither written nor read back. The picture is held in binary32 in both, so the bytes are the same.
//
// The including kernel declares its push block `g`: compose_step.slang's fields, the view's (samples, records, ow, s,
// edge), the overlay's (`overlay` and `overlayTiles`, overlay_record.slang), the conversion's rows without their chroma
// offsets (`yRow`, `cbRow` with cr's first in w, `crRest`), and two words of packed halves: `extent`, the picture's
// width and height, and `chunk`, the first row pair (or row) and how many.
#include "views.slang"
#include "../regions/compose_step.slang"
#include "output_codes.slang"

uint low(uint v) { return v & 0xffffu; }
uint high(uint v) { return v >> 16; }
uint2 source() { return uint2(low(g.extent), high(g.extent)); }
uint2 even() { return (source() + 1u) & ~1u; }
// Both chroma rows end in the 8-bit formats' zero (abi::fused_rows holds the matrix to it), which makes room for an address.
VideoRows videoRows() {
    const VideoRows rows = { g.yRow, float4(g.cbRow.xyz, 128.0), float4(g.cbRow.w, g.crRest, 128.0) };
    return rows;
}

struct Composed : IPicture {
    float3 linearAt(uint2 xy) {
        uint4 overlay = uint4(0u);
        if ((g.flags & HAS_OVERLAY) != 0u) overlay = overlayRecord(g.overlay, g.overlayTiles, xy, low(g.extent));
        const View view = { g.samples, g.records, g.flags & HAS_VIEW, g.ow, g.s, g.edge };
        return oneStep(view, xy, overlay);
    }
    // Whether every texel of the overlay tile that holds xy has one value, as far as is known without reading them: the
    // background under a flat tile, or alone.
    bool oneValue(uint2 xy) {
        if ((g.flags & HAS_VIEW) != 0u) return false;
        if ((g.flags & HAS_OVERLAY) == 0u) return true;
        return g.overlayTiles != nullptr && overlayTile(g.overlayTiles, xy, low(g.extent)).x != OVERLAY_STORED;
    }
};
