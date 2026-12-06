// Opaque forward pass (4x multisampled, pixel-rate shading) and the translucent layer-count pass.
#include "scene.slang"

struct OpaqueOut {
    float4 radiance : SV_Target0;   // RGBA16F: scene-linear radiance, alpha 1
    uint2 entity : SV_Target1;      // RG16Uint: entity id (low, high 16 bits)
};

[shader("fragment")]
OpaqueOut fsOpaque(VSOut i, bool front : SV_IsFrontFace) {
    float2 ems = fwidth(i.uv);
    Shaded s = shadeFragment(surfaceOf(i), front, ems);
    uint e = gScene.draws[i.drawIdx].meta.z;
    OpaqueOut o;
    o.radiance = float4(s.scene.rgb, 1.0);
    o.entity = uint2(e & 0xFFFFu, e >> 16);
    return o;
}

// Additive 1/255 per translucent fragment into R8Unorm (4x): after the pass each sample holds its
// translucent depth complexity in front of the opaque depth buffer (saturating at 255).
[shader("fragment")]
float4 fsCount(VSOut i) : SV_Target0 {
    return float4(1.0 / 255.0);
}
