//! mutation-safe
// The indexed-draw cases' pipeline (cpp/gpu/tests/battery/indexed_test.cpp): a mesh packed as the 3D view packs one
// (positions and normals, six floats a vertex, then uint32 indices at a byte offset into the same range), drawn either
// natively indexed (SV_VertexID is the index) or by vertex pull (SV_VertexID is the corner, and the index is read through
// a pointer). Every vertex read is bounded by the pushed vertex count, whatever an index says (the hang rule).
import common;

struct IndexedPush {
    float* vertices;
    uint* indices;     // vertex pull: the draw's first index (native: unused)
    uint vertexCount;  // at least 1
    uint pull;         // 1: vertex pull; 0: native
};
[[vk::push_constant]] ConstantBuffer<IndexedPush> gIndexed;

struct VsMesh {
    float4 position : SV_Position;
    float shade : SHADE;                 // the normal's x, interpolated
    nointerpolation uint vertex : VERTEX;  // the provoking vertex's index
};

[shader("vertex")]
VsMesh vsIndexed(uint vid : SV_VertexID) {
    uint v = gIndexed.pull != 0u ? gIndexed.indices[vid] : vid;
    v = min(v, gIndexed.vertexCount - 1u);
    float* p = gIndexed.vertices + v * 6u;
    VsMesh o;
    o.position = float4(p[0], p[1], p[2], 1.0);
    o.shade = p[3];
    o.vertex = v;
    return o;
}

// The triangle's provoking vertex, the interpolated normal and the depth, mixed into one word.
[shader("fragment")]
uint fsIndexed(VsMesh i) : SV_Target0 {
    return pldMix(i.vertex, asuint(i.shade), asuint(i.position.z), 0u);
}
