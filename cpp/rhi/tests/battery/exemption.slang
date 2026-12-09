// Validation's in-pass exemption controls (differential_test.cpp): each dispatch writes from an offset its uniforms
// give, so two dispatches of one pass write disjoint words or texels through descriptors whose ranges overlap.
struct OffsetUniforms {
    uint4 p;  // x: the first word (or column) this dispatch writes; y: the value it writes
};
struct UniformParams {
    ConstantBuffer<OffsetUniforms> u;
};
ParameterBlock<UniformParams> gU;  // group 0
struct WordParams {
    RWStructuredBuffer<uint> data;
};
ParameterBlock<WordParams> gW;  // group 1: the whole buffer
struct TexelParams {
    RWTexture2D<uint> image;
};
ParameterBlock<TexelParams> gT;  // group 2: one mip's view

[shader("compute")]
[numthreads(64, 1, 1)]
void csWriteWords(uint3 t : SV_DispatchThreadID) { gW.data[gU.u.p.x + t.x] = gU.u.p.y; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csWriteTexels(uint3 t : SV_DispatchThreadID) { gT.image[uint2(gU.u.p.x + t.x, t.y)] = gU.u.p.y; }
