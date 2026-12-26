//! mutation-safe
// The differential generator's kernels (cpp/gpu/tests/battery/differential_test.cpp). Integer and closed-form; every
// bound and index comes from the thread id and the pushed block alone (the hang rule), so a dropped dependency changes
// values and never control flow.
import common;
import palladion.gpu.push;

static const uint kReadSrc0 = 1, kReadSrc1 = 2, kWriteDst = 4, kReadTex = 8, kWriteTex = 16, kVertexWrite = 32,
                  kFragmentWrite = 64, kDegenerate = 128, kNoVertices = 256;

struct DiffPush {
    [MayBeNullIn("csMix vsDiff fsDiff")]  // kWriteDst, kVertexWrite, kFragmentWrite
    uint* dst;
    [MayBeNull] uint* src0;  // kReadSrc0
    [MayBeNull] uint* src1;  // kReadSrc1
    uint n;      // words of a byte slot, texels of a texture
    uint width;  // of a texture
    uint salt;
    uint flags;
    uint iters;
    uint depth;  // the draw's depth, in 1/256
    DescriptorHandle<Texture2D<uint>> texIn;  // handles last (push.slang)
    DescriptorHandle<RWTexture2D<uint>> texOut;
};
[[vk::push_constant]] ConstantBuffer<DiffPush> gDiff;

[shader("compute")]
[numthreads(64, 1, 1)]
void csMix(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x;
    if (i >= gDiff.n) return;
    const uint f = gDiff.flags;
    const uint a = (f & kReadSrc0) != 0 ? gDiff.src0[i] : 0u;
    const uint b = (f & kReadSrc1) != 0 ? gDiff.src1[i] : 0u;
    const uint c = (f & kReadTex) != 0 ? gDiff.texIn.Load(int3(int(i % gDiff.width), int(i / gDiff.width), 0)) : 0u;
    const uint v = pldBusy(pldMix(a ^ c, b, gDiff.salt, i), gDiff.iters);
    if ((f & kWriteDst) != 0) gDiff.dst[i] = v;
    if ((f & kWriteTex) != 0) gDiff.texOut[uint2(i % gDiff.width, i / gDiff.width)] = v ^ 0x5BD1E995u;
}

// An indirect-argument slot: a dispatch's groups at words 0-2 (enough groups of 64 for n threads), a draw's four
// words at 4-7, the rest mixed. Every word written.
[shader("compute")]
[numthreads(64, 1, 1)]
void csArgs(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x;
    if (i >= gDiff.n) return;
    uint v = pldMix(i, 0u, gDiff.salt, i);
    if (i == 0) v = (gDiff.width * gDiff.width + 63u) / 64u;
    if (i == 1 || i == 2) v = 1u;
    if (i == 3) v = 0u;
    if (i == 4) v = (gDiff.flags & kNoVertices) != 0 ? 0u : 3u;
    if (i == 5) v = 1u;
    if (i == 6 || i == 7) v = 0u;
    gDiff.dst[i] = v;
}

struct VsOut {
    float4 position : SV_Position;
    nointerpolation uint value : VALUE;
};

[shader("vertex")]
VsOut vsDiff(uint vid : SV_VertexID) {
    const uint f = gDiff.flags;
    uint a = 0u;
    if ((f & kReadSrc0) != 0) a = gDiff.src0[0] ^ gDiff.src0[1 % gDiff.n] ^ gDiff.src0[2 % gDiff.n];
    const uint v = pldMix(a, 7u, gDiff.salt, 3u);
    if ((f & kVertexWrite) != 0 && vid < gDiff.n) gDiff.dst[vid] = v ^ vid;
    float2 p = float2(vid == 1 ? 3.0 : -1.0, vid == 2 ? 3.0 : -1.0);
    if ((f & kDegenerate) != 0) p = float2(-1.0, -1.0);
    VsOut o;
    o.position = float4(p, float(gDiff.depth) / 256.0, 1.0);
    o.value = v;
    return o;
}

[shader("fragment")]
uint fsDiff(VsOut i) : SV_Target0 {
    const uint x = uint(i.position.x), y = uint(i.position.y);
    const uint k = y * gDiff.width + x;
    const uint f = gDiff.flags;
    const uint b = (f & kReadSrc1) != 0 ? gDiff.src1[k % gDiff.n] : 0u;
    const uint c = (f & kReadTex) != 0 ? gDiff.texIn.Load(int3(int(x), int(y), 0)) : 0u;
    const uint v = pldBusy(pldMix(i.value, b ^ c, gDiff.salt, k), gDiff.iters);
    if ((f & kFragmentWrite) != 0 && k < gDiff.n) gDiff.dst[k] = v;
    return v;
}
