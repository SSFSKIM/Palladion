// The frame effect's specialised form: the engine's encode (kinds.slang's csToBytes) compiled over the author's type
// (pkgtypes.slang's Tint), calling Tint.eval where the unfused chain loads the effect's product, with that product's
// rounding (binary16) applied: the fused form g.fuse.effect_encode, whose unfused oracle is pkg_effect.slang then
// g.encode.
import palladion.graph.package;
import pkgtypes;
import encodeover;

[[vk::push_constant]] ConstantBuffer<EffectEncodePush<TintParams>> gEffect;

[shader("compute")]
[numthreads(128, 1, 1)]
void csEffectEncode(uint3 t : SV_DispatchThreadID) { effectEncode<Tint, kRoundHalf>(t.x, gEffect); }
