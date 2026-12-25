// The ways to be compared.
#include "common.slang"
StructuredBuffer<float4> sE;
RWStructuredBuffer<float4> sOut;
[shader("compute")][numthreads(64, 1, 1)]
void csPlain(uint3 id : SV_DispatchThreadID) { uint i = id.x; if (i >= uint(P.a.x) || !any1(i)) return; sOut[i] = float4(surf(i).c * sE[i].rgb, 1); }  // as if light left where it came in
