// graph-check's holds arm (C12 N3, Fragment::holds; cpp/graph/check/kinds.cpp's register_lifetime): two lists of colours,
// the first of which the last kernel finds only by an address that lies in a table. The colours are multiples of 1/256, each
// sum rounded once, so the CPU gives the same words.
import testops; import palladion.gpu.push;

struct ColoursPush {
    float4* colours;
    uint count;
    uint seed;
};
[[vk::push_constant]] ConstantBuffer<ColoursPush> gColours;

[shader("compute")]
[numthreads(64, 1, 1)]
void csColours(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gColours.count) return;
    const uint h = gMix(t.x, gColours.seed, 0x5Du, 0u);
    gColours.colours[t.x] = float4(h & 255u, h >> 8 & 255u, h >> 16 & 255u, h >> 24 & 255u) * (1.0 / 256.0);
}

struct PointPush {
    uint64_t* table;
    uint64_t at;  // of the first list, which this kernel only hands on
};
[[vk::push_constant]] ConstantBuffer<PointPush> gPoint;

[shader("compute")]
[numthreads(1, 1, 1)]
void csPoint() { gPoint.table[0] = gPoint.at; }

struct FollowPush {
    uint64_t* table;
    float4* second;
    uint2 extent;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<FollowPush> gFollow;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFollow(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gFollow.extent)) return;
    const uint i = t.y * gFollow.extent.x + t.x;
    const float4* first = (float4*)gFollow.table[0];
    gFollow.output[t.xy] = gFollow.input.Load(int3(int2(t.xy), 0)) + first[i] + gFollow.second[i];
}
