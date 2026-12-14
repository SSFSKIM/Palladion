// A package-style data texel (stage 1), separate form: a Compute pass flagged kPassNoAddress writing an R32Uint product.
import palladion.graph.package;
import pkgtypes;

[[vk::push_constant]] ConstantBuffer<PackagePush<HashTexelParams, uint>> gPackage;

[shader("compute")]
[numthreads(8, 8, 1)]
void csDataTexel(uint3 t : SV_DispatchThreadID) { dataTexelMain<HashTexel, kRoundExact>(t.xy, gPackage); }
