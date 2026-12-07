// Full-screen triangle at depth 0.75 (in front of nothing: the early-test probe clears depth to 0.25 and tests Less);
// the instance index reaches the fragment shader as the layer number.
#include "vout.slang"

[shader("vertex")]
VOut vsProbe(uint vid : SV_VulkanVertexID, uint iid : SV_VulkanInstanceID) {
    VOut o;
    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    o.pos = float4(p * 2.0 - 1.0, 0.75, 1.0);
    o.inst = iid;
    return o;
}
