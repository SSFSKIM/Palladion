// [earlydepthstencil]: every fragment of the triangle fails the depth test; with the attribute the shader must not run.
#include "common.slang"

[shader("fragment")]
[earlydepthstencil]
float4 fsEarly(VOut i) : SV_Target {
    InterlockedAdd(gP.io[0], 1u);
    return float4(1.0);
}

[shader("fragment")]
float4 fsLate(VOut i) : SV_Target {
    InterlockedAdd(gP.io[1], 1u);
    return float4(1.0);
}
