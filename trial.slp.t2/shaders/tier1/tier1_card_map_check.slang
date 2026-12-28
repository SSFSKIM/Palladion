// The production glyph pixel map over a block of pixels (K6.h): CardMapGpu
// (cpp/render/tier1/tests/card_depth_gpu_test.cpp) holds its bits equal to the CPU's card_glyph_point
// (internal.h), on each backend. No pass uses this module.
#include "tier1_card_map.slang"

struct CardMapCheck {
    RWStructuredBuffer<uint> out;   // per pixel of the block: kWords words (below)
    StructuredBuffer<uint4> args;   // [0..11]: rows x, y, w (internal.h's CardGlyphMap, 16 words each); [12]: unused, unused, block x0, y0
};
ParameterBlock<CardMapCheck> gCheck;

static const uint kBlock = 512u;  // the block is kBlock x kBlock pixels
static const uint kWords = 15u;   // rows x, y, w (hi, lo); the point's hi, lo; the derivatives; ok

[shader("compute")]
[numthreads(8, 8, 1)]
void csCardMap(uint3 id : SV_DispatchThreadID) {
    uint4 a = gCheck.args[12];
    int2 p = int2(a.zw + id.xy);
    CardMap m;
    m.xa = asfloat(gCheck.args[0]);
    m.xb = asfloat(gCheck.args[1]);
    m.ya = asfloat(gCheck.args[4]);
    m.yb = asfloat(gCheck.args[5]);
    m.wa = asfloat(gCheck.args[8]);
    m.wb = asfloat(gCheck.args[9]);
    float4 cx = asfloat(gCheck.args[2]), cy = asfloat(gCheck.args[6]), cw = asfloat(gCheck.args[10]);
    m.cxy = float4(cx.xy, cy.xy);
    m.cw = cw.xy;
    uint anchor = gCheck.args[2].z;
    float2 o = float2(float(p.x - int(anchor & 0xFFFFu)), float(p.y - int(anchor >> 16)));
    float2 rx = cardRow(m.xa, m.xb, m.cxy.xy, o), ry = cardRow(m.ya, m.yb, m.cxy.zw, o), rw = cardRow(m.wa, m.wb, m.cw, o);
    float2 at, atLo;
    float4 d;
    bool ok = cardFootprint(m, anchor, p, at, atLo, d);
    uint b = (id.y * kBlock + id.x) * kWords;
    gCheck.out[b + 0u] = asuint(rx.x);
    gCheck.out[b + 1u] = asuint(rx.y);
    gCheck.out[b + 2u] = asuint(ry.x);
    gCheck.out[b + 3u] = asuint(ry.y);
    gCheck.out[b + 4u] = asuint(rw.x);
    gCheck.out[b + 5u] = asuint(rw.y);
    gCheck.out[b + 6u] = asuint(at.x);
    gCheck.out[b + 7u] = asuint(at.y);
    gCheck.out[b + 8u] = asuint(atLo.x);
    gCheck.out[b + 9u] = asuint(atLo.y);
    for (uint k = 0u; k < 4u; ++k) gCheck.out[b + 10u + k] = asuint(d[k]);
    gCheck.out[b + 14u] = ok ? 1u : 0u;
}
