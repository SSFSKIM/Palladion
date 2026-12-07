// The differential synchronisation generator's passes (gate K2.d; differential_test.cpp). Writers spin before they
// write, so a reader the backend does not make wait finds the old contents; readers copy what they find into a capture
// of their own. Each role is a group of its own, so a pass declares only what it touches. An index masked with
// u.p.w (0 at run time, unknown to the compiler) keeps each write after its spin.
static const uint kSide = 128;  // targets are kSide x kSide; buffers hold kSide * kSide words

struct DiffUniforms {
    uint4 p;  // x: seed, y: unused, z: spin iterations, w: 0
};
struct UniformParams {
    ConstantBuffer<DiffUniforms> u;
};
ParameterBlock<UniformParams> gU;  // group 0
struct SourceParams {
    StructuredBuffer<uint> data;
};
ParameterBlock<SourceParams> gS;  // group 1: the buffer a reader reads
struct TargetParams {
    RWStructuredBuffer<uint> data;
};
ParameterBlock<TargetParams> gD;  // group 2: the buffer a writer writes, or a reader's capture
struct ImageParams {
    Texture2D<uint> image;
};
ParameterBlock<ImageParams> gI;  // group 3: the texture a reader reads

uint spin(uint seed, uint n) {
    uint acc = seed;
    for (uint i = 0; i < n; ++i) acc = acc * 1664525u + 1013904223u;
    return acc;
}
uint word(uint seed, uint i, uint acc) { return (i * 2654435761u) ^ seed ^ acc; }

[shader("compute")]
[numthreads(64, 1, 1)]
void csWrite(uint3 t : SV_DispatchThreadID) {
    uint acc = spin(gU.u.p.x, gU.u.p.z);
    gD.data[t.x ^ (acc & gU.u.p.w)] = word(gU.u.p.x, t.x, acc);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csRead(uint3 t : SV_DispatchThreadID) { gD.data[t.x] = gS.data[t.x]; }
[shader("compute")]
[numthreads(8, 8, 1)]
void csReadImage(uint3 t : SV_DispatchThreadID) { gD.data[t.y * kSide + t.x] = gI.image.Load(int3(t.xy, 0)); }

struct PlainOut {
    float4 pos : SV_Position;
};
// A full-screen triangle.
[shader("vertex")]
PlainOut vsFull(uint vid : SV_VulkanVertexID) {
    PlainOut o;
    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    o.pos = float4(p * 2.0 - 1.0, 0.5, 1.0);
    return o;
}
// A triangle of no area: the vertex stage runs, no fragment does.
[shader("vertex")]
PlainOut vsNone(uint vid : SV_VulkanVertexID) {
    PlainOut o;
    o.pos = float4(0.25, 0.25, 0.5, 1.0);
    return o;
}
// Writes storage from the fragment stage (the colour output is masked off).
[shader("fragment")]
uint fsWrite(PlainOut i) : SV_Target0 {
    uint acc = spin(gU.u.p.x, gU.u.p.z);
    uint2 p = uint2(i.pos.xy);
    uint at = p.y * kSide + p.x;
    gD.data[at ^ (acc & gU.u.p.w)] = word(gU.u.p.x, at, acc);
    return 0u;
}
// Writes storage from the vertex stage: vertex i writes word i (a triangle list of no area, so no fragment runs).
[shader("vertex")]
PlainOut vsWrite(uint vid : SV_VulkanVertexID) {
    uint acc = spin(gU.u.p.x, gU.u.p.z);
    if (vid < kSide * kSide) gD.data[vid ^ (acc & gU.u.p.w)] = word(gU.u.p.x, vid, acc);
    PlainOut o;
    o.pos = float4(0.25, 0.25, 0.5, 1.0);
    return o;
}
// Writes the depth attachment: a word's top 24 bits as a depth in [0, 1), exact in Depth32Float.
[shader("fragment")]
float fsDepth(PlainOut i) : SV_Depth {
    uint acc = spin(gU.u.p.x, gU.u.p.z);
    uint2 p = uint2(i.pos.xy);
    return float(word(gU.u.p.x, p.y * kSide + p.x, acc) >> 8) / 16777216.0;
}
// Writes the colour attachment.
[shader("fragment")]
uint fsWord(PlainOut i) : SV_Target0 {
    uint acc = spin(gU.u.p.x, gU.u.p.z);
    uint2 p = uint2(i.pos.xy);
    return word(gU.u.p.x, p.y * kSide + p.x, acc);
}
[shader("fragment")]
uint fsReadData(PlainOut i) : SV_Target0 {
    uint2 p = uint2(i.pos.xy);
    return gS.data[p.y * kSide + p.x];
}
[shader("fragment")]
uint fsReadImage(PlainOut i) : SV_Target0 { return gI.image.Load(int3(int2(i.pos.xy), 0)); }

// A 16 x 16 grid of cells, six vertices each; a cell's colour read in the vertex stage, from storage (vsCells) or as a
// vertex attribute (vsAttribute, word 6 * cell of the buffer).
struct CellOut {
    float4 pos : SV_Position;
    nointerpolation uint color : COLOR;
};
float4 cellCorner(uint vid) {
    uint cell = vid / 6u, k = vid % 6u;
    uint corner = k == 0u ? 0u : k == 1u || k == 3u ? 2u : k == 2u || k == 4u ? 1u : 3u;
    float x0 = -1.0 + 0.125 * float(cell & 15u), y0 = 1.0 - 0.125 * float(cell >> 4);
    return float4(x0 + 0.125 * float(corner & 1u), y0 - 0.125 * float(corner >> 1), 0.5, 1.0);
}
[shader("vertex")]
CellOut vsCells(uint vid : SV_VulkanVertexID) {
    CellOut o;
    o.pos = cellCorner(vid);
    o.color = gS.data[(vid / 6u) * 61u];
    return o;
}
[shader("vertex")]
CellOut vsAttribute(uint vid : SV_VulkanVertexID, uint color : COLOR) {
    CellOut o;
    o.pos = cellCorner(vid);
    o.color = color;
    return o;
}
[shader("fragment")]
uint fsCells(CellOut i) : SV_Target0 { return i.color; }
