//! mutation-safe
// The battery's multisampling case (cpp/gpu/tests/battery/msaa_test.cpp): every creation DeviceFacts::msaa states, at
// every count it states, drawn into and one sample loaded back. Every bound and index from the pushed block. Samples
// are read through loadMS: Slang's Metal target emits Texture2DMS.Load as read(int2, uint), which Metal rejects.
#include "palladion/msaa.slang"

struct MsaaPush {
    uint* dst;  // csLoad*: the loaded sample's words
    float r, g, b, a;  // fsColor's value
    float z;           // vsAt's depth
    uint id;           // fsDraw's value
    uint sample;       // the sample csLoad* reads, at pixel (1, 1)
    uint pad;
    DescriptorHandle<Texture2DMS<float4>> color;  // handles last (push.slang)
    DescriptorHandle<Texture2DMS<uint>> draw;
    DescriptorHandle<Texture2DMS<float>> depth;
};
[[vk::push_constant]] ConstantBuffer<MsaaPush> gMsaa;

struct VsPos {
    float4 position : SV_Position;
};

// A triangle covering the whole target at depth z.
[shader("vertex")]
VsPos vsAt(uint vid : SV_VertexID) {
    VsPos o;
    o.position = float4(vid == 1 ? 3.0 : -1.0, vid == 2 ? 3.0 : -1.0, gMsaa.z, 1.0);
    return o;
}

[shader("fragment")]
float4 fsColor(VsPos i) : SV_Target0 {
    return float4(gMsaa.r, gMsaa.g, gMsaa.b, gMsaa.a + i.position.y * 0.0);
}

[shader("fragment")]
uint fsDraw(VsPos i) : SV_Target0 {
    return gMsaa.id + uint(i.position.y) * 0u;
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csLoadColor(uint3 t : SV_DispatchThreadID) {
    const float4 v = loadMS(gMsaa.color, int2(1, 1), int(gMsaa.sample));
    gMsaa.dst[0] = asuint(v.x);
    gMsaa.dst[1] = asuint(v.y);
    gMsaa.dst[2] = asuint(v.z);
    gMsaa.dst[3] = asuint(v.w);
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csLoadDraw(uint3 t : SV_DispatchThreadID) {
    gMsaa.dst[0] = loadMS(gMsaa.draw, int2(1, 1), int(gMsaa.sample));
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csLoadDepth(uint3 t : SV_DispatchThreadID) {
    gMsaa.dst[0] = asuint(loadMS(gMsaa.depth, int2(1, 1), int(gMsaa.sample)));
}
