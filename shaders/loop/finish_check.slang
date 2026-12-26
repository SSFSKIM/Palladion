// The finish's tests' fixtures (cpp/render/loop/tests/finish_world.h), in no production graph: a composed light copied from
// memory, with its small picture where the test gives one; and a finished picture read back as it is.
#include "../tier1/half16.slang"

struct LightPush {
    uint2* pixels;    // four halves each, row by row
    uint* records;    // to copy, or null
    uint* to;
    uint width, height;
    uint words, pad;  // of the records
    DescriptorHandle<RWTexture2D<float4>> light;
};
[[vk::push_constant]] ConstantBuffer<LightPush> gLight;

[shader("compute")]
[numthreads(8, 8, 1)]
void csLight(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gLight.width || t.y >= gLight.height) return;
    const uint at = t.y * gLight.width + t.x;
    const uint2 w = gLight.pixels[at];
    gLight.light[t.xy] = float4(unpackHalf2(w.x), unpackHalf2(w.y));
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csRecords(uint3 t : SV_DispatchThreadID) {
    if (t.x < gLight.words) gLight.to[t.x] = gLight.records[t.x];
}

struct ReadPush {
    float4* to;
    uint width, height, row0, rows;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<ReadPush> gRead;

[shader("compute")]
[numthreads(8, 8, 1)]
void csRead(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gRead.width || t.y >= gRead.height) return;
    gRead.to[t.y * gRead.width + t.x] = gRead.picture.Load(int3(int2(t.xy), 0));
}
