// The stochastic frame effect's specialised form: the encode compiled over pkgtypes.slang's Grain, with its product's
// rounding (8-bit) and the node's seed: the fused form g.fuse.grain_encode, whose unfused oracle is pkg_grain.slang then
// g.encode.
import palladion.graph.package;
import pkgtypes;
import encodeover;

[[vk::push_constant]] ConstantBuffer<EffectEncodePush<GrainParams>> gEffect;

[shader("compute")]
[numthreads(128, 1, 1)]
void csGrainEncode(uint3 t : SV_DispatchThreadID) { effectEncode<Grain, kRoundUnorm8>(t.x, gEffect); }
