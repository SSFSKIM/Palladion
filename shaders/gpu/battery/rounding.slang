//! mutation-safe
// The store-rounding probe's kernels (cpp/gpu/tests/battery/rounding_test.cpp): texel x of a one-row target gets the
// float whose bits are bits[x], from a fragment (a colour-target store) or a compute thread (a storage-image store).
// The value is built from its bit pattern by asfloat of a pushed word and reaches the store as a 32-bit float: no half
// type, no pack or unpack, nothing the compiler can fold (the word is pushed, not a constant), so the store is the only
// rounding. No loop; every index from the thread or fragment and the pushed block (the hang rule).
struct RoundPush {
    uint bits[16];
    uint n;    // texels written by csRound
    uint pad;
    DescriptorHandle<RWTexture2D<float>> target;  // handles last (push.slang); csRound only
};
[[vk::push_constant]] ConstantBuffer<RoundPush> gRound;

[shader("compute")]
[numthreads(16, 1, 1)]
void csRound(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gRound.n) return;
    gRound.target[uint2(t.x, 0)] = asfloat(gRound.bits[t.x]);
}

struct RoundPos {
    float4 position : SV_Position;
};

[shader("vertex")]
RoundPos vsRound(uint vid : SV_VertexID) {
    RoundPos o;
    o.position = float4(vid == 1 ? 3.0 : -1.0, vid == 2 ? 3.0 : -1.0, 0.5, 1.0);
    return o;
}

[shader("fragment")]
float fsRound(RoundPos i) : SV_Target0 {
    return asfloat(gRound.bits[min(uint(i.position.x), 15u)]);
}
