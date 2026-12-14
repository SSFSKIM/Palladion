// A package-style frame filter (stage 6, reach > 0, keep), separate form: a Compute pass flagged kPassNoAddress
// writing an exact RGBA32Float product.
import palladion.graph.package;
import pkgtypes;

[[vk::push_constant]] ConstantBuffer<PackagePush<MaxFilterParams, float4>> gPackage;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFrameFilter(uint3 t : SV_DispatchThreadID) { frameFilterMain<MaxFilter, kRoundExact>(t.xy, gPackage); }
