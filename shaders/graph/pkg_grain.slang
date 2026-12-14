// A package-style stochastic frame effect (stage 6), separate form: a Compute pass flagged kPassNoAddress writing an
// 8-bit product (the unfused oracle of its specialised form, grain_encode.slang).
import palladion.graph.package;
import pkgtypes;

[[vk::push_constant]] ConstantBuffer<PackagePush<GrainParams, float4>> gPackage;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFrameEffect(uint3 t : SV_DispatchThreadID) { frameEffectMain<Grain, kRoundUnorm8>(t.xy, gPackage); }
