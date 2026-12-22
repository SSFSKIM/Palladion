// The composite of a one-step exposure in the place of a stored picture: each texel of the output kinds' arithmetic
// (output_codes.slang) is composed where it is used (shaders/regions/compose_step.slang), so the picture's 16 bytes a
// texel are neither written nor read back. The picture is held in binary32 in both, so the bytes are the same.
//
// The including kernel declares its push block `g`: compose_step.slang's fields, the view's (samples, records, ow, s,
// edge), the overlay's (`overlay` and `overlayTiles`, overlay_record.slang), the conversion's rows without their chroma
// offsets (`yRow`, `cbRow` with cr's first in w, `crRest`), and two words of packed halves: `extent`, the picture's
// width and height, and `chunk`, the first row pair (or row) and how many.
//
// With FUSED_RASTER (raster_bytes.slang, raster_planes.slang) the view is not stored at all: `ow` is the four samples of
// its opaque raster, which this pass reads where the view's resolve would have. Each holds what the resolve reads there,
// the colour rounded to halves, in RGB; its alpha says what the colour is, 1 radiance and 0 display-linear, as the
// background that the target is cleared to. The resolve stores nothing else of a pixel: the first sample of four that
// are equal, or all four for the edge's own shares below. So the bytes are the same.
//
// With FUSED_LISTS too (lists_bytes.slang, lists_planes.slang) the view has something translucent. A pixel with a list has
// its four samples composed already, in `samples`, at the record that `heads` names; any other is the raster's own.
#include "views.slang"
#include "../regions/compose_step.slang"
#include "output_codes.slang"
#ifdef FUSED_RASTER
#include "../common/palladion/msaa.slang"
typedef Texture2DMS<float4> Backdrop;
#else
typedef Texture2D<float4> Backdrop;
#endif

uint low(uint v) { return v & 0xffffu; }
uint high(uint v) { return v >> 16; }
uint2 source() { return uint2(low(g.extent), high(g.extent)); }
uint2 even() { return (source() + 1u) & ~1u; }
// Both chroma rows end in the 8-bit formats' zero (abi::fused_rows holds the matrix to it), which makes room for an address.
VideoRows videoRows() {
    const VideoRows rows = { g.yRow, float4(g.cbRow.xyz, 128.0), float4(g.cbRow.w, g.crRest, 128.0) };
    return rows;
}

#ifdef FUSED_LISTS
// The composite of a pixel whose four samples are in the store: contribution's own reading of an edge's record, and of
// the one sample that the resolve keeps where the four are equal.
float3 listedStep(uint record, OverlayRec ov) {
    uint4 w[4];
    [ForceUnroll] for (uint j = 0; j < 4; ++j) w[j] = g.samples[record * 4u + j];
    const bool same = all(w[1] == w[0]) && all(w[2] == w[0]) && all(w[3] == w[0]);
    const float4 q = same ? float4(1, 0, 0, 0) : sampleShares(ov);
    float4 ow = float4(0);
    float3 s = float3(0);
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        ow += q[k] * float4(unpackHalf2(w[k].x), unpackHalf2(w[k].y));
        s += q[k] * float3(unpackHalf2(w[k].z), unpackHalf2(w[k].w).x);
    }
    return closeRun(ow, float4(s, 1), ov);
}
#endif

#ifdef FUSED_RASTER
// The composite of a pixel of the raster (compose_step.slang's oneStep, over the raster in the stored view's place).
float3 rasterStep(uint2 xy, uint4 overlay) {
    const OverlayRec ov = unpackOverlay(overlay);
#ifdef FUSED_LISTS
    const uint record = g.heads[xy.y * low(g.extent) + xy.x] - 1u;
    if (record < g.records) return listedStep(record, ov);
#endif
    float4 c[4];
    [ForceUnroll] for (uint j = 0; j < 4; ++j) c[j] = loadMS(g.ow, int2(xy), int(j));
    const bool same = all(c[1] == c[0]) && all(c[2] == c[0]) && all(c[3] == c[0]);
    const float4 q = same ? float4(1, 0, 0, 0) : sampleShares(ov);
    float4 ow = float4(0);
    float3 s = float3(0);
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        const bool lit = c[k].a > 0.5;
        ow += q[k] * (lit ? float4(0, 0, 0, 1) : float4(c[k].rgb, 0));
        s += q[k] * (lit ? c[k].rgb : float3(0));
    }
    return closeRun(ow, float4(s, 1), ov);
}
#endif

struct Composed : IPicture {
    float3 linearAt(uint2 xy) {
        uint4 overlay = uint4(0u);
        if ((g.flags & HAS_OVERLAY) != 0u) overlay = overlayRecord(g.overlay, g.overlayTiles, xy, low(g.extent));
#ifdef FUSED_RASTER
        return rasterStep(xy, overlay);
#else
        const View view = { g.samples, g.records, g.flags & HAS_VIEW, g.ow, g.s, g.edge };
        return oneStep(view, xy, overlay);
#endif
    }
};

// Whether the texels of xy's tile of the overlay have one value, `linear`, as far as is known without reading them: the
// background alone, or under a flat tile. Nothing is seen through the view transform then, so this is oneStep without it.
bool flatAt(uint2 xy, out float3 linear) {
    linear = float3(0);
    if ((g.flags & HAS_VIEW) != 0u) return false;
    uint4 all = uint4(0u);
    if ((g.flags & HAS_OVERLAY) != 0u) {
        if (g.overlayTiles == nullptr) return false;
        all = overlayTile(g.overlayTiles, min(xy, source() - 1u), low(g.extent));
        if (all.x == OVERLAY_STORED) return false;
    }
    linear = closeRun(float4(g.tables[0], g.tables[1], g.tables[2], 0), float4(0, 0, 0, 1), unpackOverlay(all));
    return true;
}
