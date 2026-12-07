// gpu-smoke: data[i] = data[i] * 2 + i.
[[vk::binding(0, 0)]] RWStructuredBuffer<float> data;

[shader("compute")]
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID) { data[id.x] = data[id.x] * 2.0 + float(id.x); }
