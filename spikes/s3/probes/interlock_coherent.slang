// The ordered-access probes again with globallycoherent resources: Slang 2026.17 emits no Coherent decoration for a
// RasterizerOrderedStructuredBuffer on SPIR-V, so a write in one interlocked invocation need not be visible to the next.
#include "vout.slang"

struct CoherentParams {
    RWStructuredBuffer<uint> out;                                    // binding 0 (unused)
    globallycoherent RWStructuredBuffer<uint> io;                    // binding 1: explicit interlock
    globallycoherent RasterizerOrderedStructuredBuffer<uint> rov;    // binding 2: ROV
};
ParameterBlock<CoherentParams> gC;

[shader("fragment")]
float4 fsRovBufferCoherent(VOut i) : SV_Target {
    uint2 p = uint2(i.pos.xy);
    uint k = p.y * kProbeW + p.x;
    uint v = gC.rov[k];
    gC.rov[k] = v * 3u + i.inst + 1u;
    return float4(1.0);
}

[shader("fragment")]
float4 fsInterlockCoherent(VOut i) : SV_Target {
    uint2 p = uint2(i.pos.xy);
    uint k = p.y * kProbeW + p.x;
    beginInvocationInterlock();
    uint v = gC.io[k];
    gC.io[k] = v * 3u + i.inst + 1u;
    endInvocationInterlock();
    return float4(1.0);
}
