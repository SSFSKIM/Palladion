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
// are equal, or all four, each of which goes through the view by itself. So the bytes are the same.
//
// With FUSED_SHADED as well (shaders/view3d/shaded_bytes.slang, shaded_planes.slang) the raster holds triangle numbers,
// `samples` is a Shaded, and the four colours are shaded here, as the view's own resolve shades them (shade.slang).
//
// With FUSED_FINISHED (finished_*.slang) the picture is also finished here (finish_picture.slang), between the two: in the
// place of the conversion's rows the block has `finish`, the address of a Finish, which holds them.
#include "views.slang"
#ifndef FUSED_FINISHED
#define UNFINISHED
#endif
#include "../regions/compose_step.slang"
#ifdef FUSED_FINISHED
#include "finish_picture.slang"
#endif
#include "output_codes.slang"
#ifdef FUSED_RASTER
#include "../common/palladion/msaa.slang"
#ifdef FUSED_SHADED
#include "scene_types.slang"
#define SHADED ((Shaded*)g.samples)
#include "shade.slang"
typedef Texture2DMS<uint> Backdrop;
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
// Both chroma rows end in the format's zero, 128 for 8 bits and 512 for 10 (abi::fused_rows holds the matrix to it),
// which makes room for an address.
VideoRows videoRows(float zero = 128.0) {
#ifdef FUSED_FINISHED
    Finish* f = (Finish*)g.finish;
    const VideoRows rows = { float4(f.yRow[0], f.yRow[1], f.yRow[2], f.yRow[3]), float4(f.cbRow[0], f.cbRow[1], f.cbRow[2], zero),
                             float4(f.cbRow[3], f.crRest[0], f.crRest[1], zero) };
#else
    const VideoRows rows = { g.yRow, float4(g.cbRow.xyz, zero), float4(g.cbRow.w, g.crRest, zero) };
#endif
    return rows;
}

#ifdef FUSED_RASTER
// The composite of a pixel of the raster (compose_step.slang's oneStep, over the raster in the stored view's place).
float3 rasterStep(uint2 xy, uint4 overlay) {
    const OverlayRec ov = unpackOverlay(overlay);
    if (ov.a == 1.0) return srgbDecode(ov.o);
    float4 c[4];
#ifdef FUSED_SHADED
    uint id[4];
    [ForceUnroll] for (uint j = 0; j < 4; ++j) id[j] = loadMS(g.ow, int2(xy), int(j));
    sampleColours(id, int2(xy), SHADED->step[0].background.rgb, c);
#else
    [ForceUnroll] for (uint j = 0; j < 4; ++j) c[j] = loadMS(g.ow, int2(xy), int(j));
#endif
    Places p;
    p.apart = any(c[1] != c[0]) || any(c[2] != c[0]) || any(c[3] != c[0]);
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        const bool lit = c[k].a > 0.5;
        p.at[k] = placeWith(lit ? float4(0, 0, 0, 1) : float4(c[k].rgb, 0), lit ? c[k].rgb : float3(0));
    }
    return closeRun(p, 1.0, ov);
}
#endif

// The picture that is coded, from what a pixel is composed to.
float3 shownOf(uint2 xy, float3 composed) {
#ifdef FUSED_FINISHED
    return finished((Finish*)g.finish, xy, composed);
#else
    return composed;
#endif
}
float3 composedAt(uint2 xy) {
    uint4 overlay = uint4(0u);
    if ((g.flags & HAS_OVERLAY) != 0u) overlay = overlayRecord(g.overlay, g.overlayTiles, xy, low(g.extent));
#ifdef FUSED_RASTER
    return rasterStep(xy, overlay);
#else
    const View view = { g.samples, g.records, g.flags & HAS_VIEW, g.ow, g.s, g.edge };
    return shownOf(xy, oneStep(view, xy, overlay));
#endif
}
struct Composed : IPicture {
    float3 linearAt(uint2 xy) { return composedAt(xy); }
    float3 valueAt(uint2 xy) { return finalValue(composedAt(xy)); }
    float3 encodedAt(uint2 xy) { return encodedValue(composedAt(xy)); }
};
#ifndef FUSED_FINISHED  // none of those outputs is finished here
// The same for the outputs beside sRGB. What one is made by lies behind the composite's tables, whose fourth word says
// where: a picture with an exposure, which is that word otherwise, is never coded here (fused_pass::refusal).
OutputBlock outputBlock() {
    const OutputBlock o = { g.tables, asuint(g.tables[3]) };
    return o;
}
struct ComposedWide : IPicture {
    OutputBlock output;
    float3 linearAt(uint2 xy) { return composedAt(xy); }
    float3 valueAt(uint2 xy) { return float3(0); }  // no conversion to 10 bits asks for it
    float3 encodedAt(uint2 xy) { return outputValue(output, composedAt(xy)); }
};
#endif
#if defined(FUSED_SHADED) || defined(FUSED_SQUARES)
// Shading waits for memory again and again, and its cost differs from pixel to pixel: a thread for each pixel of a square
// does it, where a thread for each block of the output would shade the block's texels one after another. The group keeps
// what the conversion takes of the picture, valueAt for 8 bits or encodedAt for 10, and then packs the blocks.
// SQUARE is in px, fused_outputs.h's kShadedSquare. In squares of 8, which are four times as many groups with memory to
// share and a barrier, a kernel that shades nothing took 1.03 ms of an L4 for a 4K picture, and so 0.67.
static const uint SQUARE = 16u;
static const int EIGHT_BITS = 0, TEN_BITS = 1, WIDE_OUTPUT = 2;
groupshared float3 groupPicture[SQUARE * SQUARE];
struct ShadedPicture : IPicture {
    uint2 origin;
    float3 kept(uint2 xy) {
        const uint2 at = xy - origin;
        return groupPicture[SQUARE * at.y + at.x];
    }
    float3 linearAt(uint2 xy) { return float3(0); }  // no conversion by blocks asks for it
    float3 valueAt(uint2 xy) { return kept(xy); }
    float3 encodedAt(uint2 xy) { return kept(xy); }
};
#endif
#ifdef FUSED_SHADED
// The square of a group, counted from the chunk's first row; `at` is the thread's place in it. No output reads past the
// picture's own last column and row.
ShadedPicture shadedSquare<let AS : int>(uint2 group, uint2 at) {
    const uint2 origin = uint2(SQUARE * group.x, 2u * low(g.chunk) + SQUARE * group.y), xy = origin + at;
    if (all(xy < source()) && xy.y < 2u * (low(g.chunk) + high(g.chunk))) {
        const float3 lin = composedAt(xy);
        if (AS == WIDE_OUTPUT) groupPicture[SQUARE * at.y + at.x] = outputValue(outputBlock(), lin);
        else groupPicture[SQUARE * at.y + at.x] = AS == TEN_BITS ? encodedValue(lin) : finalValue(lin);
    }
    GroupMemoryBarrierWithGroupSync();
    const ShadedPicture picture = { origin };
    return picture;
}
#endif

#ifdef FUSED_SQUARES
// The same over a stored view, whose pixels at the scene's edges take the look more than once (square_places.slang).
#include "../regions/square_places.slang"
struct StoredSquare<let AS : int> : ISquare {
    uint2 origin;
    View view() { const View v = { g.samples, g.records, g.flags & HAS_VIEW, g.ow, g.s, g.edge }; return v; }
    OverlayRec over(uint2 at) {
        uint4 overlay = uint4(0u);
        if ((g.flags & HAS_OVERLAY) != 0u) overlay = overlayRecord(g.overlay, g.overlayTiles, origin + at, low(g.extent));
        return unpackOverlay(overlay);
    }
    void keep(uint2 at, float3 composed) {
        const float3 linear = shownOf(origin + at, composed);
        groupPicture[SQUARE * at.y + at.x] = AS == TEN_BITS ? encodedValue(linear) : finalValue(linear);
    }
    int pixel(uint2 at, out Parts light) {
        light = { float4(0), float4(0) };
        const uint2 xy = origin + at;
        if (any(xy >= source()) || xy.y >= 2u * (low(g.chunk) + high(g.chunk))) return DONE;
        const OverlayRec ov = over(at);
        if (ov.a == 1.0) {
            keep(at, srgbDecode(ov.o));
            return DONE;
        }
        StoredPlaces stored;
        const Mean mean = stepMean(view(), xy, ov, stored);
        light = mean.p;
        return nearEnough(mean, 1.0) ? ONE : APART;
    }
    Parts place(uint2 at, uint j, out float share) {
        const StoredPlaces stored = { g.samples + 4u * (g.edge.Load(int3(origin + at, 0)) - 1u) };
        return shareOf(stored, j, sampleShares(over(at)), share);
    }
    float4 front(uint2 at) { return float4(0); }
    void join(uint2 at, float3 picture) { keep(at, underOverlay(picture, over(at))); }
};
ShadedPicture storedSquare<let AS : int>(uint2 group, uint2 at, uint i) {
    const StoredSquare<AS> square = { uint2(SQUARE * group.x, 2u * low(g.chunk) + SQUARE * group.y) };
    bySquare(square, at, i);
    const ShadedPicture picture = { square.origin };
    return picture;
}
#endif

// Whether the texels of xy's tile of the overlay have one value, `linear`, as far as is known without reading them: the
// background alone, or under a flat tile. Nothing is seen through the view transform then, so this is oneStep without it.
bool flatAt(uint2 xy, out float3 linear) {
    linear = float3(0);
#ifdef FUSED_FINISHED
    return false;  // grain and corners are each pixel's own
#else
    if ((g.flags & HAS_VIEW) != 0u) return false;
    uint4 all = uint4(0u);
    if ((g.flags & HAS_OVERLAY) != 0u) {
        if (g.overlayTiles == nullptr) return false;
        all = overlayTile(g.overlayTiles, min(xy, source() - 1u), low(g.extent));
        if (all.x >= OVERLAY_OPAQUE) return false;
    }
    linear = closeRun(everywhere({ float4(g.tables[0], g.tables[1], g.tables[2], 0), float4(0) }), 1.0, unpackOverlay(all));
    return true;
#endif
}
// The same for a block at xy whose chroma, where it is `sited` at the top left, reads the column and the row before it.
bool flatAbout(uint2 xy, bool sited, out float3 linear) {
    linear = float3(0);
    if (sited && any(xy % OVERLAY_TILE == 0u)) return false;
    return flatAt(xy, linear);
}
