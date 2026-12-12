// The fusion arm's fused forms: each computes its chain's last product in one kernel, applying each elided product's
// rounding where the unfused chain stores and loads it (fusion's second condition). Built twice:
//  - in pld_graph_shaders with NO_CONTRACT, as the registered fused forms g.fuse.F1 to F4;
//  - in pld_graph_control_shaders without it: the fusion control, the kinds g.ctl.F1 to F4, which must differ from the
//    unfused chain on at least one input on each GPU, showing the arm can see what it guards. The control runs on an
//    unmutated device under derived synchronisation, and these kernels are straight-line arithmetic with no loop and no
//    index taken from data, so nothing in it can hang a GPU.
import palladion.graph.forms;
import testops;

struct FusedPush {
    float4 p[6];   // per link, its p0 and p1
    uint2 origin;
    uint2 extent;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<FusedPush> gFused;

#define PLD_FUSED(NAME, BODY)                                         \
    [shader("compute")]                                               \
    [numthreads(8, 8, 1)]                                             \
    void NAME(uint3 t : SV_DispatchThreadID) {                        \
        if (any(t.xy >= gFused.extent)) return;                       \
        const uint2 xy = gFused.origin + t.xy;                        \
        float4 v = gFused.input.Load(int3(int2(xy), 0));              \
        BODY                                                          \
        gFused.output[xy] = roundExact4(v);                           \
    }

// F1: g.mad.h16 -> g.over.f32
PLD_FUSED(csF1, v = roundHalf4(opMad(v, gFused.p[0], gFused.p[1])); v = opOver(v, gFused.p[2], gFused.p[3]);)
// F2: g.over.u8 -> g.lerp.f32
PLD_FUSED(csF2, v = roundUnorm84(opOver(v, gFused.p[0], gFused.p[1])); v = opLerp(v, gFused.p[2], gFused.p[3]);)
// F3: g.lerp.h16 -> g.mad.u8 -> g.over.f32
PLD_FUSED(csF3, v = roundHalf4(opLerp(v, gFused.p[0], gFused.p[1])); v = roundUnorm84(opMad(v, gFused.p[2], gFused.p[3]));
                v = opOver(v, gFused.p[4], gFused.p[5]);)
// F4: g.mad.u8 -> g.lerp.h16 -> g.mad.f32
PLD_FUSED(csF4, v = roundUnorm84(opMad(v, gFused.p[0], gFused.p[1])); v = roundHalf4(opLerp(v, gFused.p[2], gFused.p[3]));
                v = opMad(v, gFused.p[4], gFused.p[5]);)
