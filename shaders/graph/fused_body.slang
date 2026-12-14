// The fused kernels' text (not a module: #included by fused.slang, fused_hw8.slang and fused_hw16.slang, each of which
// imports what it needs and defines ROUND_H16 and ROUND_U8, the rounding applied where the unfused chain stores and
// loads a binary16 or an 8-bit product).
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
PLD_FUSED(csF1, v = ROUND_H16(opMad(v, gFused.p[0], gFused.p[1])); v = opOver(v, gFused.p[2], gFused.p[3]);)
// F2: g.over.u8 -> g.lerp.f32
PLD_FUSED(csF2, v = ROUND_U8(opOver(v, gFused.p[0], gFused.p[1])); v = opLerp(v, gFused.p[2], gFused.p[3]);)
// F3: g.lerp.h16 -> g.mad.u8 -> g.over.f32
PLD_FUSED(csF3, v = ROUND_H16(opLerp(v, gFused.p[0], gFused.p[1])); v = ROUND_U8(opMad(v, gFused.p[2], gFused.p[3]));
                v = opOver(v, gFused.p[4], gFused.p[5]);)
// F4: g.mad.u8 -> g.lerp.h16 -> g.mad.f32
PLD_FUSED(csF4, v = ROUND_U8(opMad(v, gFused.p[0], gFused.p[1])); v = ROUND_H16(opLerp(v, gFused.p[2], gFused.p[3]));
                v = opMad(v, gFused.p[4], gFused.p[5]);)
