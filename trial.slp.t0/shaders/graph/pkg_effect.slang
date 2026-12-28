// A package-style frame effect (stage 6), separate form: a Compute pass flagged kPassNoAddress writing a binary16
// product (the unfused oracle of its specialised form, effect_encode.slang).
import palladion.graph.package;
import pkgtypes;

[[vk::push_constant]] ConstantBuffer<PackagePush<TintParams, float4>> gPackage;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFrameEffect(uint3 t : SV_DispatchThreadID) { frameEffectMain<Tint, kRoundHalf>(t.xy, gPackage); }
