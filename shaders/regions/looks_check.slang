// The views of the build's table (views.slang), and from GLOWS on what bloom starts from (look_light.slang), each over a list of colours: the kernel of cpp/render/regions/tests/looks_gpu_test.cpp.
#include "overlay_over.slang"
#include "palladion/look_light.slang"
struct LooksPush {
    float4* light;
    float4* shown;
    float* tables;
    uint count;
    uint view;
};
[[vk::push_constant]] ConstantBuffer<LooksPush> g;
static const uint GLOWS = 1000u;  // and a look of look_light.slang
float ocioTableAt(uint i) { return g.tables[i]; }

[shader("compute")]
[numthreads(64, 1, 1)]
void csLooks(uint3 t : SV_DispatchThreadID) {
    if (t.x < g.count) g.shown[t.x] = float4(g.view >= GLOWS ? lookLight(g.view - GLOWS, g.light[t.x].xyz) : viewLight(g.view, g.light[t.x].xyz), 1);
}
