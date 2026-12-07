// Compiled to SPIR-V and to MSL by the pinned slangc (tests/deps).
struct Params { RWStructuredBuffer<float> data; };
ParameterBlock<Params> gParams;

[shader("compute")]
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) { gParams.data[id.x] = gParams.data[id.x] * 2.0; }
