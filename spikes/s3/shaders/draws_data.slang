// Draws workstream: per-draw data three ways, one image. Table: a storage-buffer record indexed by the instance index
// (firstInstance = draw index). Group: a uniform buffer in a bind group switched per draw. Push: push constants
// (Vulkan) / the Metal 4 backend's per-encoder ring bound at argument-table slot 4.
#include "draws_common.slang"

struct DrawParams { ConstantBuffer<DrawRec> rec; };
ParameterBlock<DrawParams> gDraw;

// register(b4, space4): b4 = rhi::kPushConstantSlot, so Slang emits [[buffer(4)]] on Metal; on SPIR-V it is a PushConstant
// block, and space4 keeps the explicit register out of space 0 (register(b4) alone moves every ParameterBlock up one set).
[[vk::push_constant]] ConstantBuffer<DrawRec> gPush : register(b4, space4);

[shader("vertex")]
DrawVOut vsDrawTable(float2 p : POSITION, uint iid : SV_VulkanInstanceID) {
    DrawRec d = gFrame.draws[iid];
    return placeDraw(d.rect, d.color, d.meta, p);
}

[shader("vertex")]
DrawVOut vsDrawGroup(float2 p : POSITION) {
    return placeDraw(gDraw.rec.rect, gDraw.rec.color, gDraw.rec.meta, p);
}

[shader("vertex")]
DrawVOut vsDrawPush(float2 p : POSITION) {
    return placeDraw(gPush.rect, gPush.color, gPush.meta, p);
}

[shader("fragment")]
float4 fsDrawColor(DrawVOut i) : SV_Target0 {
    return i.color;
}
