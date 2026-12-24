//! metal tile_fold.metal
//! metal-entry tile tkTileFold gScene
// The end of a view's pass over tile memory (tile_draw.slang): a kernel, once a tile, puts each sample's layers in order
// (tile_fold.metal, since Slang has no tile memory), and the functions here blend them and store what the view's readers
// have. What a pixel keeps is tileStore's alone: another product replaces it and nothing above it.
#define VIEW_RESOLVE
#include "tier1_list.slang"
#include "resolve_pixel.slang"

// The pixels asked for: x0 | y0 << 16 and x1 | y1 << 16.
bool tileAsked(uint2 p) {
    return all(p >= uint2(gRes.firstRow & 0xffffu, gRes.firstRow >> 16)) && all(p < uint2(gRes.width & 0xffffu, gRes.width >> 16));
}

Acc stackOf(float4 ow, float4 st, uint front) {
    Acc a;
    a.O = ow.xyz; a.W = ow.w; a.S = st.xyz; a.T = st.w; a.front = front;
    return a;
}
// A layer under the sample's stack: (O, W), (S, T) and the front's key.
void tileUnder(uint4 layer, inout float4 ow, inout float4 st, inout uint front) {
    Acc a = stackOf(ow, st, front);
    Frag f;
    f.z = 0; f.id = layer.y; f.rg = layer.z; f.ba = layer.w;
    under(a, f);
    ow = float4(a.O, a.W); st = float4(a.S, a.T); front = a.front;
}
// The stack over the header's opaque surface, or over the background: the sample's words.
uint4 tileEnd(uint2 header, float4 ow, float4 st, inout uint front) {
    Acc a = stackOf(ow, st, front);
    const uint draw = header.y >> 16;
    const float3 opaque = float3(unpackHalf2(header.x), h2f(header.y & 0xffffu));
    const bool lit = draw != 0u && (gScene.draws[draw - 1u].meta.x & kFlagDisplay) == 0u;
    const uint4 words = endStack(a, draw, opaque, lit, gScene.step[0].background.rgb);
    front = a.front;
    return words;
}
void tileStore(uint2 p, uint4 w0, uint4 w1, uint4 w2, uint4 w3, uint front) {
    const uint4 words[4] = { w0, w1, w2, w3 };
    storePixel(words, int2(p), front);
}
// A list longer than any that is ordered: the frame is refused.
void tileTooLong() { gRes.report->truncated.max(1u); }

// So that slangc writes the functions above, whose changed arguments keep it from `export`: nothing is made from it.
[shader("compute")]
[numthreads(1, 1, 1)]
void csTileFunctions(uint3 t : SV_DispatchThreadID) {
    float4 ow = 0.0, st = 0.0;
    uint front = 0u;
    tileUnder(uint4(t, 0u), ow, st, front);
    const uint4 w = tileEnd(t.xy, ow, st, front);
    if (tileAsked(t.xy)) tileStore(t.xy, w, w, w, w, front);
    else tileTooLong();
}
