struct Cluster {
    float3 center; uint first;    // the first of its triangles, in the clusters' order
    float3 extent; uint triangles;
    uint corners, count, cull, bytes;  // the first of its corners in the corner table; its corners; faces left out; the first of its byte indices
};
struct Draw { uint first, triangles, cull; };
struct Push {
    float4 toClip[4];
    float* vertices;     // six floats each
    uint* indices;       // of today's order, or of the clusters'
    Cluster* clusters;
    uint* corners;       // a cluster's corner -> a vertex
    uint* packed;        // a cluster's triangles: three bytes, in a word each
    uint* chunkCull;     // a word for each 128 triangles of today's order: triangles << 2 | faces left out
    uint* visible;       // the clusters of a class, one after another; the class's start is firstVisible
    uint* commands;      // counts, then commands
    uint* seen;          // a bit a cluster: what the picture shows; 0 for all
    uint first, count, form, room;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
float4 clip(float3 p) { return g.toClip[0] * p.x + g.toClip[1] * p.y + g.toClip[2] * p.z + g.toClip[3]; }
float3 vertexAt(uint i) { float* v = g.vertices + 6u * i; return float3(v[0], v[1], v[2]); }

struct Out { float4 pos : SV_Position; nointerpolation uint id : ID; };
struct OutFaces { float4 pos : SV_Position; nointerpolation uint id : ID; nointerpolation uint faces : FACES; };
// today's
[shader("vertex")]
OutFaces vsPull(uint vid : SV_VertexID) {
    OutFaces o;
    const uint t = g.first + vid / 3u;
    o.id = t + 1u;
    o.faces = g.chunkCull[t >> 7u] & 3u;
    o.pos = clip(vertexAt(g.indices[3u * t + vid % 3u]));
    return o;
}
[shader("fragment")]
uint fsPull(OutFaces i, bool front : SV_IsFrontFace) : SV_Target0 {
    if ((i.faces & (front ? 1u : 2u)) != 0u) discard;
    return i.id;
}
[shader("fragment")]
uint fsPlain(OutFaces i) : SV_Target0 { return i.id; }
[shader("fragment")]
uint fsId(Out i) : SV_Target0 { return i.id; }
// indexed, the triangle's number from the primitive's
[shader("vertex")]
float4 vsIndexed(uint vid : SV_VertexID) : SV_Position { return clip(vertexAt(vid)); }
[shader("fragment")]
uint fsPrimitive(uint t : SV_PrimitiveID) : SV_Target0 { return g.first + t + 1u; }
// one command a cluster
struct OutBase { float4 pos : SV_Position; nointerpolation uint base : ID; };
[shader("vertex")]
OutBase vsCluster(uint vid : SV_VulkanVertexID, uint inst : SV_VulkanInstanceID) {
    OutBase o;
    o.base = g.clusters[inst].first;
    o.pos = clip(vertexAt(vid));
    return o;
}
[shader("vertex")]
OutBase vsClusterBytes(uint vid : SV_VulkanVertexID, uint inst : SV_VulkanInstanceID) {
    OutBase o;
    const Cluster c = g.clusters[inst];
    o.base = c.first;
    o.pos = clip(vertexAt(c.corners + vid));
    return o;
}
[shader("fragment")]
uint fsBase(OutBase i, uint t : SV_PrimitiveID) : SV_Target0 { return i.base + t + 1u; }

bool shown(Cluster c, uint k) {
    if (g.seen != nullptr && (g.seen[k >> 5u] >> (k & 31u) & 1u) == 0u) return false;
    const float4 at = clip(c.center);
    float4 x = g.toClip[0], y = g.toClip[1], z = g.toClip[2];
    // w + x, w - x, w + y, w - y
    const float4 v = float4(at.w + at.x, at.w - at.x, at.w + at.y, at.w - at.y);
    const float4 a = abs(float4(x.w + x.x, x.w - x.x, x.w + x.y, x.w - x.y)) * c.extent.x +
                     abs(float4(y.w + y.x, y.w - y.x, y.w + y.y, y.w - y.y)) * c.extent.y +
                     abs(float4(z.w + z.x, z.w - z.x, z.w + z.y, z.w - z.y)) * c.extent.z;
    return all(v + a >= 0.0);
}
// counts: 4 words a class (three): for commands' count, or a mesh dispatch's x, 1, 1. Then the commands.
[shader("compute")]
[numthreads(64, 1, 1)]
void csCull(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.count) return;
    const Cluster c = g.clusters[t.x];
    if (!shown(c, t.x)) return;
    uint n;
    InterlockedAdd(g.commands[4u * c.cull], 1u, n);
    const uint at = g.form == 3u ? t.x : c.cull * g.room + n;  // 3: in place, what is hidden stays an empty command
    if (g.form == 0u) g.visible[at] = t.x;
    else {
        uint* o = g.commands + 16u + 5u * at;
        o[0] = 3u * c.triangles, o[1] = 1u, o[2] = g.form == 1u ? 3u * c.first : c.bytes, o[3] = 0u, o[4] = t.x;
    }
}
struct Vert { float4 pos : SV_Position; };
struct Prim { nointerpolation uint id : ID; };
[shader("fragment")]
uint fsMesh(Vert v, Prim p) : SV_Target0 { return p.id; }
[shader("mesh")]
[numthreads(64, 1, 1)]
[outputtopology("triangle")]
void msCluster(uint3 group : SV_GroupID, uint t : SV_GroupIndex, out indices uint3 tris[128], out vertices Vert verts[64], out primitives Prim prims[128]) {
    const Cluster c = g.clusters[g.visible[g.first + group.x]];
    SetMeshOutputCounts(c.count, c.triangles);
    if (t < c.count) verts[t].pos = clip(vertexAt(c.corners + t));
    [unroll] for (uint h = 0; h < 2; ++h) {
        const uint i = t + 64u * h;
        if (i < c.triangles) {
            const uint w = g.packed[c.first + i];
            tris[i] = uint3(w & 255u, w >> 8u & 255u, w >> 16u & 255u);
            prims[i].id = c.first + i + 1u;
        }
    }
}
// culls where it draws
[shader("mesh")]
[numthreads(64, 1, 1)]
[outputtopology("triangle")]
void msWhole(uint3 group : SV_GroupID, uint t : SV_GroupIndex, out indices uint3 tris[128], out vertices Vert verts[64], out primitives Prim prims[128]) {
    const uint k = g.first + group.x + 1024u * group.y;
    const bool in = group.x + 1024u * group.y < g.count && shown(g.clusters[k], k);
    const Cluster c = g.clusters[k];
    SetMeshOutputCounts(in ? c.count : 0u, in ? c.triangles : 0u);
    if (!in) return;
    if (t < c.count) verts[t].pos = clip(vertexAt(c.corners + t));
    [unroll] for (uint h = 0; h < 2; ++h) {
        const uint i = t + 64u * h;
        if (i < c.triangles) {
            const uint w = g.packed[c.first + i];
            tris[i] = uint3(w & 255u, w >> 8u & 255u, w >> 16u & 255u);
            prims[i].id = c.first + i + 1u;
        }
    }
}
[[vk::binding(0, 0)]] Texture2DMS<uint> ids;
[shader("compute")]
[numthreads(8, 8, 1)]
void csRead(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.first || t.y >= g.count) return;
    for (uint s = 0; s < 4; ++s) g.visible[4u * (t.y * g.first + t.x) + s] = ids.Load(int2(t.xy), int(s));
}
