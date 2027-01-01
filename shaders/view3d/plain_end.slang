//! metal plain_end.metal
//! metal-entry tile tkPlainSolid g
//! metal-entry tile tkPlainPixels g
//! metal-entry tile tkPlainBlocks g
// The end of a plain view's pass over tile memory (plain_draw.slang, cpp/render/view3d/plain.h): a kernel with a thread for each
// two by two pixels puts what lies over one another in order, takes the look of light that is seen through something, lays the
// frame's overlay over it and writes the video's two planes; with PLAIN_PICTURE, engine.composite's picture; with PLAIN_FINISHED the
// planes of what engine.finish makes of it, where that asks no light of other pixels (finish_step.h). The kernels are in
// plain_end.metal, since Slang has no tile memory; the functions here say what they compute.
import palladion.gpu.push;
#ifdef PLAIN_FINISHED
#include "loop/finish_picture.slang"
#endif
struct PlainEnd {
    float* tables;  // composite_step's: the background, the exposure, and the looks' tables
    [MayBeNull] uint4* overlay;
    [MayBeNull] uint4* overlayTiles;
    uint* nodes;
    [MayBeNull] Atomic<uint>* truncated;
    [MayBeNull] Atomic<uint>* cells;  // none of a picture's
#ifdef PLAIN_FINISHED
    uint64_t finish;  // of a Finish with the rows; an integer, since Metal allows no pointer to textures here
    [MayBeNull] uint4* fixedOver;  // the overlay that is fixed to the frame
    [MayBeNull] uint4* fixedTiles;
    uint2 pad;
#else
    float4 yRow;
    float4 chromaRows;
#endif
    uint extent;  // the width and the height, halves
    uint rows;    // from which to which, halves
    uint flags;
    float dither;  // PLAIN_FINISHED: finish_picture.slang's, by how much the codes of neighbours are set apart
#ifdef PLAIN_PICTURE
    DescriptorHandle<RWTexture2D<float4>> picture;
#else
    DescriptorHandle<RWTexture2D<float>> luma;
    DescriptorHandle<RWTexture2D<float2>> chroma;
#endif
};
[[vk::push_constant]] ConstantBuffer<PlainEnd> g;
#include "views.slang"
#include "regions/compose_step.slang"
#include "loop/output_codes.slang"
#include "loop/row_cells.slang"

uint2 plainSize() { return uint2(g.extent & 0xffffu, g.extent >> 16); }
bool plainHas(uint2 p) { return all(p < plainSize()) && p.y >= (g.rows & 0xffffu) && p.y < g.rows >> 16; }
// The overlay's records at a block's four pixels; false where it has none. What they wait for is asked once and at once: no other tile of the
// picture is worked on meanwhile, as this kernel holds the tile's memory.
bool plainInks(uint2 block, inout uint4 a, inout uint4 b, inout uint4 c, inout uint4 d) {
    if ((g.flags & HAS_OVERLAY) == 0u) return false;
    const uint2 p = block * 2u, to = min(p + 1u, plainSize() - 1u);
    if (g.overlayTiles == nullptr) {
        const uint w = plainSize().x;
        a = g.overlay[p.y * w + p.x], b = g.overlay[p.y * w + to.x], c = g.overlay[to.y * w + p.x], d = g.overlay[to.y * w + to.x];
        return true;
    }
    const uint4 tile = overlayTile(g.overlayTiles, p, plainSize().x);
    if (tile.x < OVERLAY_OPAQUE) {
        a = b = c = d = tile;
        return any(tile != 0u);
    }
    const uint2 inside = p % OVERLAY_TILE;
    const uint at = inside.y * OVERLAY_TILE + inside.x;
    if (tile.x == OVERLAY_OPAQUE) {
        const uint4 up = g.overlay[tile.y + at / 2u], low = g.overlay[tile.y + (at + OVERLAY_TILE) / 2u], whole = uint4(OVERLAY_WHOLE);
        a = uint4(up.xy, whole.zw), b = uint4(up.zw, whole.zw), c = uint4(low.xy, whole.zw), d = uint4(low.zw, whole.zw);
    } else {
        a = g.overlay[tile.y + at], b = g.overlay[tile.y + at + 1u], c = g.overlay[tile.y + at + OVERLAY_TILE], d = g.overlay[tile.y + at + OVERLAY_TILE + 1u];
    }
    return true;
}
// At one pixel; zeros: nothing.
uint4 plainInk(uint2 p) { return (g.flags & HAS_OVERLAY) == 0u ? uint4(0u) : overlayRecord(g.overlay, g.overlayTiles, p, plainSize().x); }
// What each of a pixel's samples counts for under the overlay; false where that hides them all.
bool plainShares(uint4 ink, inout float4 shares) {
    const OverlayRec ov = unpackOverlay(ink);
    shares = sampleShares(ov);
    return ov.a != 1.0;
}
float3 plainLook(float3 light) { return toneMap(light); }
bool plainAlike(float3 low, float3 high) { return alike(low, high, 1.0); }
// What a sample holds is times kept_of (plain.cpp); this undoes it.
float plainKept() { return ofFinish(EXPOSED) ? max(1.0, 1.0 / g.tables[3]) : 1.0; }
float3 plainBackground() { return float3(g.tables[0], g.tables[1], g.tables[2]); }
// A pixel as it is stored, from what lies under the overlay there (zeros: none).
#if defined(PLAIN_PICTURE) || defined(PLAIN_FINISHED)
float3 plainComposed(float3 under, uint4 ink, uint flags) {
    const OverlayRec ov = unpackOverlay(ink);
    if (ov.a == 1.0) return srgbDecode(ov.o);
    return all(ink.xy == 0u) ? under : overlayOver(ov.o, ov.a, under, (flags & OVERLAY_ABOVE) != 0u);
}
#endif
#ifdef PLAIN_PICTURE
float3 plainValue(uint2 p, float3 under) { return under; }
float3 plainInkedValue(uint2 p, float3 under, uint4 ink, uint flags) { return plainComposed(under, ink, flags); }
#elif defined(PLAIN_FINISHED)
// finishedLight's, which leaves its end, in codes, to this.
float3 plainValue(uint2 p, float3 c) {
    float3 e = encodeLight(finishedLight((Finish*)g.finish, p, c));
    if (g.dither != 0.0) e += g.dither * ditherAt(p);
    e = saturate(e);
    if (g.fixedOver == nullptr) return e;
    const OverlayRec ov = unpackOverlay(overlayRecord(g.fixedOver, g.fixedTiles, p, plainSize().x));
    return saturate(ov.o + (1.0 - ov.a) * e);
}
float3 plainInkedValue(uint2 p, float3 under, uint4 ink, uint flags) { return plainValue(p, plainComposed(under, ink, flags)); }
#else  // in sRGB's numbers, in which the overlay is laid on: underOverlay's, and no more than white
float3 plainValue(uint2 p, float3 c) {
    c = saturate(c);
    return select(c <= 0.0031308, 12.92 * c, 1.055 * pow(max(c, 1e-6), 1.0 / 2.4) - 0.055);
}
float3 plainInkedValue(uint2 p, float3 under, uint4 ink, uint flags) {
    const OverlayRec ov = unpackOverlay(ink);
    return saturate(ov.o + (1.0 - ov.a) * srgbEncode(under));
}
#endif
// A block's four pixels, the upper left one first. `codes`: what the cell of its tile takes of it.
void plainStore(uint2 block, float3 a, float3 b, float3 c, float3 d, inout uint2 codes) {
    const float3 v[4] = { a, b, c, d };
#ifdef PLAIN_PICTURE
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        const uint2 p = block * 2u + uint2(k & 1u, k >> 1u);
        if (plainHas(p)) g.picture[p] = float4(v[k], 1.0);
    }
#else
#ifdef PLAIN_FINISHED
    Finish* f = (Finish*)g.finish;
    const float4 yRow = { f.yRow[0], f.yRow[1], f.yRow[2], f.yRow[3] }, chromaRows = { f.chromaRows[0], f.chromaRows[1], f.chromaRows[2], f.chromaRows[3] };
#else
    const float4 yRow = g.yRow, chromaRows = g.chromaRows;
#endif
    const VideoRows m = { yRow, float4(chromaRows.xy, 112.0, 128.0), float4(112.0, chromaRows.zw, 128.0) };
    uint y = 0u;
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        const uint code = lumaCode(m, v[k]);
        y += code;
        g.luma[block * 2u + uint2(k & 1u, k >> 1u)] = unorm8Value(code);
    }
    const uint2 cc = chromaCode(m, ((a + b) + c) + d);
    g.chroma[block] = float2(unorm8Value(cc.x), unorm8Value(cc.y));
    codes = cellCodes(y, cc.x, cc.y);
#endif
}
// To the sums of the square of 16 x 16 pixels that holds this block (outputs.h, kPlaneCells), which begin at 0: a number of 64 bits. Several
// threads add to it, as a kernel over tile memory has no memory of its group's.
void plainCell(uint2 block, uint2 sum) {
    if (g.cells == nullptr || !plainHas(block * 2u) || all(sum == 0u)) return;
    const uint2 more = packedCodes(sum);
    const uint at = 2u * (block.y / 8u * ((((plainSize().x + 1u) & ~1u) + 15u) / 16u) + block.x / 8u);
    const uint had = g.cells[at].add(more.x);
    g.cells[at + 1u].add(more.y + (had + more.x < had ? 1u : 0u));
}
// A list longer than any that is ordered: the frame is refused.
void plainTooLong() { if (g.truncated != nullptr) g.truncated[0].max(1u); }
uint* plainNodes() { return g.nodes; }

// So that slangc writes the functions above: nothing is made from it.
[shader("compute")]
[numthreads(1, 1, 1)]
void csPlainFunctions(uint3 t : SV_DispatchThreadID) {
    float4 shares = 0.0;
    float3 v = plainBackground();
    uint2 codes = 0u;
    uint4 ink = plainInk(t.xy);
    if (!plainHas(t.xy) || !plainInks(t.xy, ink, ink, ink, ink) || !plainShares(ink, shares)) return plainTooLong();
    if (plainAlike(shares.xyz, v)) v = plainLook(shares.xyz) * plainKept();
    v = plainInkedValue(t.xy, plainValue(t.xy, v), ink, g.flags);
    plainStore(t.xy, v, v, v, v, codes);
    plainCell(t.xy, codes + plainNodes()[t.z]);
}
