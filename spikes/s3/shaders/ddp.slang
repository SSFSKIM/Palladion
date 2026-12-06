// Dual depth peeling (Bavoil & Myers 2008) at 4x with sample-rate shading: every pass peels the nearest and the
// farthest remaining layer of each sample. Native backends only: it needs MAX blending on RG32Float (not
// blendable on a core WebGPU device), RG32Float as a multisampled attachment (not multisample-capable there) and
// five colour attachments of 40 bytes per sample (core limit: 32).
//
// It is measured for speed and is NOT exact under the tie-break rule: all fragments at the extreme depth of a
// sample are blended in the same pass in rasterisation order — "under" on the front side (first drawn ends up in
// front), "over" on the back side (last drawn ends up in front) — and coinciding fragments of one draw are
// blended twice instead of collapsing into one layer.
#include "scene.slang"

struct DualParams {
    Texture2DMS<float> opaqueDepth;
    Texture2DMS<float4> prevDepth;    // RG32Float: x = nearest remaining depth, y = -(farthest remaining depth)
};
ParameterBlock<DualParams> gDual;

static const float kNone = -1.0e30;

[shader("fragment")]
float4 fsDualInit(VSOut i, uint s : SV_SampleIndex) : SV_Target0 {
    DepthPlane dp = depthPlane(i.clip);
    float z = sampleDepth(dp, int2(i.pos.xy), int(s));
    if (z < loadMS(gDual.opaqueDepth, int2(i.pos.xy), int(s))) discard;
    return float4(z, -z, 0.0, 0.0);
}

struct DualOut {
    float4 depth : SV_Target0;          // MAX blend
    float4 frontScene : SV_Target1;     // under blend
    float4 frontDisplay : SV_Target2;   // under blend
    float4 backScene : SV_Target3;      // over blend
    float4 backDisplay : SV_Target4;    // over blend
};

[shader("fragment")]
DualOut fsDualPeel(VSOut i, bool front : SV_IsFrontFace, uint s : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    float z = sampleDepth(dp, p, int(s));
    if (z < loadMS(gDual.opaqueDepth, p, int(s))) discard;
    float2 prev = loadMS(gDual.prevDepth, p, int(s)).xy;
    float nearZ = prev.x, farZ = -prev.y;
    if (z > nearZ || z < farZ) discard;                 // peeled by an earlier pass
    DualOut o;
    o.depth = float4(kNone, kNone, 0.0, 0.0);
    o.frontScene = float4(0);
    o.frontDisplay = float4(0);
    o.backScene = float4(0);
    o.backDisplay = float4(0);
    if (z < nearZ && z > farZ) {                        // strictly inside: a candidate for the next pass
        o.depth = float4(z, -z, 0.0, 0.0);
        return o;
    }
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    if (z == nearZ) {
        o.frontScene = sh.scene;
        o.frontDisplay = sh.display;
    } else {
        o.backScene = sh.scene;
        o.backDisplay = sh.display;
    }
    return o;
}
