// A package-style data texel (stage 1) into a binary16 product, separate form: a Compute pass flagged kPassNoAddress
// whose wrapper rounds the author's float4 with roundHalf before its store.
import palladion.graph.package;
import pkgtypes;

[[vk::push_constant]] ConstantBuffer<PackagePush<HashTexelParams, float4>> gPackage;

[shader("compute")]
[numthreads(8, 8, 1)]
void csDataTexel(uint3 t : SV_DispatchThreadID) { dataTexelMain<FieldTexel, kRoundHalf>(t.xy, gPackage); }
