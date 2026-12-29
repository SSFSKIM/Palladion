//! metal tile_draw.metal
//! metal-entry fragment fsTileLayer gScene
//! metal-entry fragment fsTileCard gScene
// A step of a view in one pass over tile memory (view.cpp's tile member), the draws. Each sample keeps two targets of four
// words: a header (the opaque surface's colour r | g << 16, its b | (draw + 1) << 16, how many layers arrived, the head of
// those past the first) and the first layer (its depth, key, colour rg, colour ba). The opaque surfaces are drawn by the
// entries here. A layer reads the sample it is drawn over, which Slang cannot say: those entries are in tile_draw.metal, for
// storage alone; what they compute are the functions here, the list member's own, so that the two give one picture.
//
// An entry that reads its sample runs a time a sample, but for the part in its own body that no sample decides, which runs
// once a pixel. A call that is left in it counts as the sample's. So what a layer's entry calls here is a leaf of the text
// that Slang writes (everything beneath is [ForceInline]; PER_PIXEL in corners.slang), and the entry flattens it.
// cpp/render/view3d/tests/tile_rate.py checks it.
#define PER_PIXEL [ForceInline]
#include "tier1_geometry.slang"
#include "tier1_list.slang"
#include "tier1_card.slang"
#include "one_plane.slang"

OPAQUE

uint4 header(OpaqueOut c) { return uint4(packHalf2(c.color.r, c.color.g), f2h(c.color.b) | c.draw << 16, 0u, 0u); }
[shader("fragment")]
uint4 fsTileSolid(VSOut i, bool front : SV_IsFrontFace) : SV_Target0 {
    if (culled(i.faces, front)) discard;
    return header(opaque<kLightsDynamic>(i, front));
}
// Of draws whose faces the pass leaves out: without a discard the GPU shades no surface that another one hides.
[shader("fragment")]
uint4 fsTileSolidFacing(VSOut i, bool front : SV_IsFrontFace) : SV_Target0 { return header(opaque<kLightsDynamic>(i, front)); }
struct SolidCut {
    uint4 header : SV_Target0;
    uint cover : SV_Coverage;
};
[shader("fragment")]
SolidCut fsTileSolidCut(VSOut i, bool front : SV_IsFrontFace) {
    SolidCut o;
    o.cover = culled(i.faces, front) ? 0u : coverAt(i.triangle, i.pos);
    if (o.cover == 0u) discard;
    o.header = header(opaque<kLightsDynamic>(i, front));
    return o;
}

// The depth at the centre of pixel p, as msaa.slang's depthPlane and depthAt have it. The slopes are of tileNdcZ, taken in the
// entry's own body: inside a function that it calls they are wrong where a triangle covers a pixel in part.
export float tileNdcZ(float4 clip) { return clip.z / clip.w; }
export float tileCentreDepth(float4 clip, float2 slope, int2 p) {
    const float3 ndc = clip.xyz / clip.w;
    const float2 size = float2(gScene.step[0].size.xy);
    const float3 at = float3((ndc.x * 0.5 + 0.5) * size.x, (0.5 - ndc.y * 0.5) * size.y, ndc.z);
    const float2 pos = float2(p) + 0.5;
    return at.z + slope.x * (pos.x - at.x) + slope.y * (pos.y - at.y);
}
export float tileSampleDepth(float centre, float2 slope, uint s) { return sampleDepthAt(centre, slope, s); }
export float tilePlaneRoom(float depth, float2 slope) { return planeRoom(depth, slope); }

// A layer's key and its colour in two words, and the samples that see it. Its entry is written by hand (tile_draw.metal), and nothing there
// gives this module's statics their first values, as Slang does in an entry of its own: what is read of them is set here.
export uint4 tileLayer(float4 pos, float4 clip, float3 world, float3 nrm, float value, uint draw, uint triangle, uint faces, bool front) {
    forgetMarks();
    if (culled(faces, front)) return uint4(0u);
    VSOut i;
    i.pos = pos; i.clip = clip; i.world = world; i.nrm = nrm; i.value = value;
    i.draw = draw; i.triangle = triangle; i.faces = faces;
    const uint cover = isCut(chunkAt(triangle).looks) ? coverAt(triangle, pos) : 15u;
    const float4 c = shade<kLightsDynamic>(i, front);
    return uint4(draw << 16, packHalf2(c.r, c.g), packHalf2(c.b, c.a), cover);
}

// vsCard's, and the card's depth plane, which a vertex reads so that no fragment has to: cardDepth's record.
struct TileCardOut {
    float4 pos : SV_Position;
    float3 world : WORLDPOS;
    nointerpolation uint glyph : GLYPHIDX;
    nointerpolation uint anchor : CARDANCHOR;
    nointerpolation float4 xa : CARDXA;
    nointerpolation float4 xb : CARDXB;
    nointerpolation float4 ya : CARDYA;
    nointerpolation float4 yb : CARDYB;
    nointerpolation float4 wa : CARDWA;
    nointerpolation float4 wb : CARDWB;
    nointerpolation float4 cxy : CARDCXY;
    nointerpolation float2 cw : CARDCW;
    nointerpolation float4 planeA : PLANEA;
    nointerpolation float4 planeB : PLANEB;
    nointerpolation float4 planeC : PLANEC;
};
[shader("vertex")]
TileCardOut vsTileCard(uint vid : SV_VulkanVertexID) {
    const CardVSOut c = cardVertex(gScene.first + vid);
    TileCardOut o;
    o.pos = c.pos;
    o.world = c.world;
    o.glyph = c.glyph;
    o.anchor = c.anchor;
    o.xa = c.xa; o.xb = c.xb; o.ya = c.ya; o.yb = c.yb; o.wa = c.wa; o.wb = c.wb; o.cxy = c.cxy; o.cw = c.cw;
    const DrawRec plane = gScene.draws[cardOf(gCard.glyphs[c.glyph].meta.x).look.meta.w];
    o.planeA = plane.mvp[0];
    o.planeB = plane.mvp[1];
    o.planeC = float4(plane.mvp[2].xy, plane.mvp[3].xy);
    return o;
}
export float3 tileCardDepth(float4 a, float4 b, float4 c, uint anchor, int2 p) {
    return cardPlaneDepth(a, b, float4(c.x, c.y, asfloat(anchor), 0.0), float4(c.z, c.w, 0.0, 0.0), p);
}
export uint4 tileCard(uint glyph, int2 p, float4 xa, float4 xb, float4 ya, float4 yb, float4 wa, float4 wb, float4 cxy, float2 cw,
                      uint anchor, float3 world, bool front) {
    const float4 c = cardColour<kLightsDynamic>(glyph, p, cardMapIn(xa, xb, ya, yb, wa, wb, cxy, cw), anchor, world, front);
    const uint4 meta = gCard.glyphs[glyph].meta;
    return uint4(meta.x << 16 | meta.y, packHalf2(c.r, c.g), packHalf2(c.b, c.a), cardLayerKept(c) ? 15u : 0u);
}

// Which node a layer past a sample's first is put in, one more than its number; 0: there was no room, and the frame is drawn
// again with more. The nodes are in kStripes parts with a counter each, 64 bytes apart, and a tile of 16 pixels takes from
// one, its neighbours from others: with one counter every core waits for the others. After the parts comes one with a
// counter of its own that all tiles take from once their part is full, so that a few deep tiles do not make every part large.
static const uint kStripes = 64u;  // tile.cpp's
export uint tileTake(uint2 p) {
    const uint stripe = ((p.x >> 4) + (p.y >> 4) * 5u) % kStripes;
    BumpCounter* own = gScene.counter + 4u * stripe;
    const uint node = bumpTakeGuarded(own, 1u);
    if (!bumpRefused(node)) return stripe * own->capacity + node + 1u;
    const uint more = bumpTakeGuarded(gScene.counter + 4u * kStripes, 1u);
    return bumpRefused(more) ? 0u : kStripes * own->capacity + more + 1u;
}
