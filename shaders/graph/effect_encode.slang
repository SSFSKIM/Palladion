// The frame effect's specialised form: the engine's encode (kinds.slang's csToBytes) compiled over the author's type
// (pkgtypes.slang's Tint), calling Tint.eval where the unfused chain loads the effect's product, with that product's
// rounding (binary16) applied: the fused form g.fuse.effect_encode, whose unfused oracle is pkg_effect.slang then
// g.encode.
import palladion.graph.package;
import pkgtypes;

struct EffectEncodePush {
    uint* bytes;
    uint width;
    uint first;
    uint count;
    uint pad0;
    uint pad1;
    uint pad2;
    TintParams params;
    DescriptorHandle<Texture2D<float4>> input;
};
[[vk::push_constant]] ConstantBuffer<EffectEncodePush> gEffect;

[shader("compute")]
[numthreads(64, 1, 1)]
void csEffectEncode(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gEffect.count) return;
    const uint r = gEffect.first + t.x;
    const uint2 xy = uint2(r % gEffect.width, r / gEffect.width);
    const float4 c = gEffect.input.Load(int3(int2(xy), 0));
    const uint4 v = asuint(roundForm<kRoundHalf>(Tint.eval(gEffect.params, float2(xy) + 0.5, c)));
    const uint o = t.x * 4u;
    gEffect.bytes[o] = v.x;
    gEffect.bytes[o + 1u] = v.y;
    gEffect.bytes[o + 2u] = v.z;
    gEffect.bytes[o + 3u] = v.w;
}
