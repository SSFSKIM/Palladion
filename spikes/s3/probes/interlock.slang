// Ordered fragment access: an order-dependent read-modify-write per pixel (v = v * 3 + layer + 1), one
// full-screen triangle per instance, through a rasterizer-ordered buffer, through explicit interlock, and unordered.
#include "vout.slang"

struct InterlockParams {
    RWStructuredBuffer<uint> out;                    // binding 0 (unused)
    RWStructuredBuffer<uint> io;                     // binding 1: interlock and unordered variants
    RasterizerOrderedStructuredBuffer<uint> rov;     // binding 2: ROV variant
};
ParameterBlock<InterlockParams> gI;

[shader("fragment")]
float4 fsRovBuffer(VOut i) : SV_Target {
    uint2 p = uint2(i.pos.xy);
    uint k = p.y * kProbeW + p.x;
    uint v = gI.rov[k];
    gI.rov[k] = v * 3u + i.inst + 1u;
    return float4(1.0);
}

[shader("fragment")]
float4 fsInterlock(VOut i) : SV_Target {
    uint2 p = uint2(i.pos.xy);
    uint k = p.y * kProbeW + p.x;
    beginInvocationInterlock();
    uint v = gI.io[k];
    gI.io[k] = v * 3u + i.inst + 1u;
    endInvocationInterlock();
    return float4(1.0);
}

[shader("fragment")]
float4 fsUnordered(VOut i) : SV_Target {
    uint2 p = uint2(i.pos.xy);
    uint k = p.y * kProbeW + p.x;
    uint v = gI.io[k];
    gI.io[k] = v * 3u + i.inst + 1u;
    return float4(1.0);
}
