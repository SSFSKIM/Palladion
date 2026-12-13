// graph-check's Unorm8EncodeEqualsTheModel (required): the device's 8-bit code and value, through the forms' functions
// as the shipped kernels call them (unorm8Code, and roundUnorm84 on a float4, as ops.slang and fused.slang do), at
// inputs the CPU gives: the binary32 neighbours of every half-code point (k + 1/2) / 255. The CPU model is exact.cpp's
// (two binary32 roundings, the scale and the half's add), so this shows per executor that the device's multiply and
// add are each rounded as IEEE binary32 at the inputs where the code depends on it.
// Straight-line, no loop and no index taken from data: nothing here can hang a GPU.
import palladion.graph.forms;

struct Unorm8Push {
    float4 x[6];  // this dispatch's inputs, 4 to a thread
    uint first;   // the first input's index among all of them
    uint count;   // the float4s of x in use
    uint* words;  // per input j: words[2j] its code, words[2j + 1] its value's bits
};
[[vk::push_constant]] ConstantBuffer<Unorm8Push> gUnorm8;

[shader("compute")]
[numthreads(8, 1, 1)]
void csUnorm8(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gUnorm8.count) return;
    const float4 v = gUnorm8.x[t.x];
    const float4 r = roundUnorm84(v);
    const uint j = gUnorm8.first + t.x * 4u;
    gUnorm8.words[2u * j] = unorm8Code(v.x);
    gUnorm8.words[2u * j + 1u] = asuint(r.x);
    gUnorm8.words[2u * j + 2u] = unorm8Code(v.y);
    gUnorm8.words[2u * j + 3u] = asuint(r.y);
    gUnorm8.words[2u * j + 4u] = unorm8Code(v.z);
    gUnorm8.words[2u * j + 5u] = asuint(r.z);
    gUnorm8.words[2u * j + 6u] = unorm8Code(v.w);
    gUnorm8.words[2u * j + 7u] = asuint(r.w);
}
