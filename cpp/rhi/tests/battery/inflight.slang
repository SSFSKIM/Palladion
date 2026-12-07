// A small frame for frames in flight (gate K2.b): compute writes the frame's triangles (vertices and indices in one
// buffer), a 4x pass draws them and resolves, compute post-processes into a storage texture, and a copy reads it back.
// Every frame differs (the frame number moves the triangles and their colours).
struct FrameUniforms {
    uint4 p;  // x: frame, y: spin iterations before the writes, z, w: 0
};

uint spin(uint seed, uint n) {
    uint acc = seed;
    for (uint i = 0; i < n; ++i) acc = acc * 1664525u + 1013904223u;
    return acc;
}

struct GeometryParams {
    ConstantBuffer<FrameUniforms> u;
    RWStructuredBuffer<uint> geometry;  // 48 vertices (x, y, colour) from word 0, 48 indices from word 256
};
ParameterBlock<GeometryParams> gGeometry;

struct PostParams {
    ConstantBuffer<FrameUniforms> u;
    Texture2D<float4> resolved;
    RWTexture2D<float4> post;
};
ParameterBlock<PostParams> gPost;

[shader("compute")]
[numthreads(16, 1, 1)]
void csGeometry(uint3 t : SV_DispatchThreadID) {
    uint f = gGeometry.u.p.x, k = t.x;
    uint acc = spin(f + k, gGeometry.u.p.y);
    uint color = ((k * 53u + f * 29u) & 255u) | (((k * 97u + f * 7u) & 255u) << 8) | (((f * 41u + k) & 255u) << 16) |
                 (200u << 24);
    for (uint v = 0; v < 3u; ++v) {
        uint h = (k * 3u + v) * 2654435761u + f * 40503u;
        float x = float((h >> 7) % 113u) / 56.0 - 1.0;
        float y = float((h >> 17) % 109u) / 54.0 - 1.0;
        uint at = ((k * 3u + v) ^ (acc & gGeometry.u.p.w)) * 3u;
        gGeometry.geometry[at] = asuint(x);
        gGeometry.geometry[at + 1u] = asuint(y);
        gGeometry.geometry[at + 2u] = color;
        gGeometry.geometry[256u + k * 3u + v] = k * 3u + v;
    }
}

struct TriIn {
    float2 pos : POSITION;
    uint color : COLOR;
};
struct TriOut {
    float4 pos : SV_Position;
    float4 color : COLOR;
};
[shader("vertex")]
TriOut vsTri(TriIn i) {
    TriOut o;
    o.pos = float4(i.pos, 0.5, 1.0);
    o.color = float4(float(i.color & 255u), float((i.color >> 8) & 255u), float((i.color >> 16) & 255u),
                     float(i.color >> 24)) / 255.0;
    return o;
}
[shader("fragment")]
float4 fsTri(TriOut i) : SV_Target0 { return i.color; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csPost(uint3 t : SV_DispatchThreadID) {
    uint acc = spin(gPost.u.p.x, gPost.u.p.y);
    float4 c = gPost.resolved.Load(int3(t.xy, 0));
    gPost.post[t.xy ^ (acc & gPost.u.p.w)] = float4(1.0 - c.x, c.z, c.y, float(gPost.u.p.x & 255u) / 255.0);
}
