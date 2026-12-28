// The fusion arm's pointwise test kinds, unfused: g.<op>.<form>, one entry per operation and form, each reading its
// input texel and storing its result with its form's rounding (palladion/graph/forms.slang). Straight-line arithmetic,
// no loop, no index taken from data.
import palladion.graph.forms;
import testops;

struct OpPush {
    float4 p0;
    float4 p1;
    uint2 origin;  // the region this dispatch covers
    uint2 extent;
    DescriptorHandle<Texture2D<float4>> input;  // handles last (palladion/gpu/push.slang)
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<OpPush> gOp;

float4 opIn(uint2 xy) { return gOp.input.Load(int3(int2(xy), 0)); }

#define PLD_OP(NAME, OP, ROUND)                                       \
    [shader("compute")]                                               \
    [numthreads(8, 8, 1)]                                             \
    void NAME(uint3 t : SV_DispatchThreadID) {                        \
        if (any(t.xy >= gOp.extent)) return;                          \
        const uint2 xy = gOp.origin + t.xy;                           \
        gOp.output[xy] = ROUND(OP(opIn(xy), gOp.p0, gOp.p1));          \
    }

PLD_OP(csMad_h16, opMad, roundHalf4)
PLD_OP(csMad_u8, opMad, roundUnorm84)
PLD_OP(csMad_f32, opMad, roundExact4)
PLD_OP(csOver_h16, opOver, roundHalf4)
PLD_OP(csOver_u8, opOver, roundUnorm84)
PLD_OP(csOver_f32, opOver, roundExact4)
PLD_OP(csLerp_h16, opLerp, roundHalf4)
PLD_OP(csLerp_u8, opLerp, roundUnorm84)
PLD_OP(csLerp_f32, opLerp, roundExact4)
