// Whether a driver contracts a*b+c (design 4.12, fusion condition 4). Built twice: as is, and with contraction
// pinned off (pgl_shader NO_CONTRACT: NoContraction on every SPIR-V float operation, `#pragma METAL fp contract(off)`
// in the MSL). contract_test.cpp compares both against the CPU's unfused and fused results.
struct ContractPush {
    float* a;
    float* b;
    float* c;
    float* mad;   // a * b + c
    float* over;  // c + (1 - a) * b, the shape of the composite's `over`
    uint n;
};
[[vk::push_constant]] ConstantBuffer<ContractPush> g;

[shader("compute")]
[numthreads(64, 1, 1)]
void csContract(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.n) return;
    float a = g.a[t.x], b = g.b[t.x], c = g.c[t.x];
    g.mad[t.x] = a * b + c;
    g.over[t.x] = c + (1.0 - a) * b;
}
