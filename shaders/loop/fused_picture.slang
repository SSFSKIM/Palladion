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
// With FUSED_SHADED as well (shaders/view3d/shaded_bytes.slang, shaded_planes.slang) the raster holds triangle numbers,
// `samples` is a Shaded, and the four colours are shaded here, as the view's own resolve shades them (shade.slang).
#include "views.slang"
#include "../regions/compose_step.slang"
#include "output_codes.slang"
#ifdef FUSED_RASTER
#include "../common/palladion/msaa.slang"
#ifdef FUSED_SHADED
#include "scene_types.slang"
#define SHADED ((Shaded*)g.samples)
#include "shade.slang"
#if PQ_IDF == 0
typedef Texture2DMS<uint> Backdrop;
uint idIn(uint v) { return v; }
#else
typedef Texture2DMS<float4> Backdrop;
#if PQ_IDF == 1
uint idIn(float4 v) { return uint(v.x); }
#else
uint idIn(float4 v) { return uint(v.x) | uint(v.y) << 11; }
#endif
#endif
#else
typedef Texture2DMS<float4> Backdrop;
#endif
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

#ifdef FUSED_RASTER
// The composite of a pixel of the raster (compose_step.slang's oneStep, over the raster in the stored view's place).
float3 rasterStep(uint2 xy, uint4 overlay) {
    const OverlayRec ov = unpackOverlay(overlay);
    float4 c[4];
#ifdef FUSED_SHADED
    uint id[4];
    [ForceUnroll] for (uint j = 0; j < 4; ++j) id[j] = idIn(loadMS(g.ow, int2(xy), PQ_LOAD_ONE ? 0 : int(j)));
    sampleColours(id, int2(xy), SHADED->step[0].background.rgb, c);
#else
    [ForceUnroll] for (uint j = 0; j < 4; ++j) c[j] = loadMS(g.ow, int2(xy), int(j));
#endif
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

float3 composedAt(uint2 xy) {
    uint4 overlay = uint4(0u);
    if ((g.flags & HAS_OVERLAY) != 0u) overlay = overlayRecord(g.overlay, g.overlayTiles, xy, low(g.extent));
#ifdef FUSED_RASTER
    return rasterStep(xy, overlay);
#else
    const View view = { g.samples, g.records, g.flags & HAS_VIEW, g.ow, g.s, g.edge };
    return oneStep(view, xy, overlay);
#endif
}
struct Composed : IPicture {
    uint3 codeAt(uint2 xy) { return finalCode(composedAt(xy)); }
    uint lumaAt(VideoRows m, uint2 xy, float3 value) { return lumaCode(m, value); }
};
#ifdef FUSED_SHADED
// Shading waits for memory again and again, and its cost differs from pixel to pixel: a thread for each pixel of a square
// does it, where a thread for each block of the output would shade the block's texels one after another. The group keeps
// the picture's codes, all that an output reads of it, with the luma's above them, and then codes the blocks. Few threads
// do that while the others wait, so it is left as little as can be.
static const uint SQUARE = 16u;  // px; fused_outputs.h's kShadedSquare
groupshared uint groupCodes[SQUARE * SQUARE];
struct Coded : IPicture {
    uint2 origin;
    uint3 codeAt(uint2 xy) {
        const uint2 at = xy - origin;
        const uint c = groupCodes[SQUARE * at.y + at.x];
        return uint3(c, c >> 8, c >> 16) & 0xffu;
    }
    uint lumaAt(VideoRows m, uint2 xy, float3 value) {
        const uint2 at = xy - origin;
        return groupCodes[SQUARE * at.y + at.x] >> 24;
    }
};
// The square of a group, counted from the chunk's first row; `at` is the thread's place in it, and `luma` the code of its
// own texel, which past an odd edge is the edge's again.
Coded codeSquare(uint2 group, uint2 at, VideoRows m, out uint luma) {
    const uint2 origin = uint2(SQUARE * group.x, 2u * low(g.chunk) + SQUARE * group.y);
    luma = 0u;
    if ((SQUARE * group.y + at.y) / 2u < high(g.chunk) && origin.x + at.x < even().x) {
        const uint3 c = finalCode(composedAt(min(origin + at, source() - 1u)));
        luma = lumaCode(m, codeValue(c));
        groupCodes[SQUARE * at.y + at.x] = c.x | c.y << 8 | c.z << 16 | luma << 24;
    }
    GroupMemoryBarrierWithGroupSync();
    const Coded picture = { origin };
    return picture;
}
#endif

// Whether the texels of xy's tile of the overlay have one value, `linear`, as far as is known without reading them: the
// background alone, or under a flat tile. Nothing is seen through the view transform then, so this is oneStep without it.
bool flatAt(uint2 xy, out float3 linear) {
    linear = float3(0);
    if ((g.flags & HAS_VIEW) != 0u) return false;
    uint4 all = uint4(0u);
    if ((g.flags & HAS_OVERLAY) != 0u) {
        if (g.overlayTiles == nullptr) return false;
        all = overlayTile(g.overlayTiles, min(xy, source() - 1u), low(g.extent));
        if (all.x >= OVERLAY_OPAQUE) return false;
    }
    linear = closeRun(float4(g.tables[0], g.tables[1], g.tables[2], 0), float4(0, 0, 0, 1), unpackOverlay(all));
    return true;
}
