// graph-check's regional stage with an instance CPU fragment (L8's oracle arm, g.run.cpu): g.mad.f32's arithmetic with
// its two operands read by address from the stream slot its node's CPU work filled before any pass, so every rectangle
// of a run reads the same values whole. One entry over the region the pass is handed (origin and extent).
import palladion.graph.forms;
import testops;

struct StreamOpPush {
    float4* params;  // p0 then p1: the node's stream slot
    uint2 origin;    // the region this dispatch covers
    uint2 extent;
    DescriptorHandle<Texture2D<float4>> input;  // handles last (palladion/gpu/push.slang)
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<StreamOpPush> gStreamOp;

[shader("compute")]
[numthreads(8, 8, 1)]
void csMadStream_f32(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gStreamOp.extent)) return;
    const uint2 xy = gStreamOp.origin + t.xy;
    const float4 a = gStreamOp.input.Load(int3(int2(xy), 0));
    gStreamOp.output[xy] = roundExact4(opMad(a, gStreamOp.params[0], gStreamOp.params[1]));
}
