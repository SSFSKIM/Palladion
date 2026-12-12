// The store probes (graph-check's PinEvidenceRecorded; recorded, failing nothing): how this device's own conversions
// round, read on the device and never assumed.
//  - csStoreProbe stores unrounded values, pushed at run time, to an RGBA16Float and an RGBA8Unorm storage texture
//    (a compute kernel's image store), and writes, for the binary16 values, the cast pair's result
//    (hwround.slang's hwRoundHalf4: UnpackHalf2x16(PackHalf2x16(v)).x on SPIR-V, a conversion to half and back on
//    Metal; the same pair as shaders/tier1/half16.slang's, not that file's function) beside the forms' roundHalf.
//  - csLoadProbe loads both textures back (a load of either format is exact) into words.
// cpp/graph/check/evidence.cpp chooses the values (ties on both neighbour parities, a quarter and three quarters of
// the way, both signs) and names the direction each store took. The fragment store (a render pass writing the
// attachment) is not probed yet.
//
// Straight-line, one thread, no loop and no index taken from data: nothing in it can hang a GPU. Its pushed blocks are
// 96 and 32 bytes on both targets (StoreProbePush and LoadProbePush in cpp/graph/check/pushes.h).
import palladion.graph.forms;
import hwround;

struct StoreProbePush {
    float4 half0;  // the binary16 values, 8
    float4 half1;
    float4 unorm0;  // the 8-bit values, 8
    float4 unorm1;
    uint* pair;     // 16 words: the cast pair's results (8), then roundHalf's (8)
    uint2 pad;
    DescriptorHandle<RWTexture2D<float4>> out16;  // RGBA16Float, 2 x 1
    DescriptorHandle<RWTexture2D<float4>> out8;   // RGBA8Unorm, 2 x 1
};
[[vk::push_constant]] ConstantBuffer<StoreProbePush> gStore;

void words4(uint* w, uint at, float4 v) {
    w[at] = asuint(v.x);
    w[at + 1u] = asuint(v.y);
    w[at + 2u] = asuint(v.z);
    w[at + 3u] = asuint(v.w);
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csStoreProbe(uint3 t : SV_DispatchThreadID) {
    gStore.out16[uint2(0, 0)] = gStore.half0;
    gStore.out16[uint2(1, 0)] = gStore.half1;
    gStore.out8[uint2(0, 0)] = gStore.unorm0;
    gStore.out8[uint2(1, 0)] = gStore.unorm1;
    words4(gStore.pair, 0u, hwRoundHalf4(gStore.half0));
    words4(gStore.pair, 4u, hwRoundHalf4(gStore.half1));
    words4(gStore.pair, 8u, roundHalf4(gStore.half0));
    words4(gStore.pair, 12u, roundHalf4(gStore.half1));
}

struct LoadProbePush {
    uint* words;  // 16 words: the binary16 texture's 8 values, then the 8-bit texture's
    uint2 pad;
    DescriptorHandle<Texture2D<float4>> in16;
    DescriptorHandle<Texture2D<float4>> in8;
};
[[vk::push_constant]] ConstantBuffer<LoadProbePush> gLoad;

[shader("compute")]
[numthreads(1, 1, 1)]
void csLoadProbe(uint3 t : SV_DispatchThreadID) {
    words4(gLoad.words, 0u, gLoad.in16.Load(int3(0, 0, 0)));
    words4(gLoad.words, 4u, gLoad.in16.Load(int3(1, 0, 0)));
    words4(gLoad.words, 8u, gLoad.in8.Load(int3(0, 0, 0)));
    words4(gLoad.words, 12u, gLoad.in8.Load(int3(1, 0, 0)));
}
