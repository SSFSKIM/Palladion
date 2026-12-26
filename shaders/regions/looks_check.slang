// The views of the build's table (views.slang), each over a list of colours: the kernel of cpp/render/regions/tests/looks_gpu_test.cpp.
#include "overlay_over.slang"
struct LooksPush {
    float4* light;
    float4* shown;
    float* tables;
    uint count;
    uint view;
};
[[vk::push_constant]] ConstantBuffer<LooksPush> g;
float ocioTableAt(uint i) { return g.tables[i]; }

[shader("compute")]
[numthreads(64, 1, 1)]
void csLooks(uint3 t : SV_DispatchThreadID) {
    if (t.x < g.count) g.shown[t.x] = float4(viewLight(g.view, g.light[t.x].xyz), 1);
}
