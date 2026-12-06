// Opaque forward pass (4x multisampled, pixel-rate shading).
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
