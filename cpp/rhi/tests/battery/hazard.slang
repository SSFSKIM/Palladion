// Battery passes for derived synchronisation (gate K2.b). Writers spin before they write, so that a reader the backend
// does not make wait finds the old contents; readers spin before they read (a writer that does not wait for them
// changes what they find). Every value is exact and computed on the CPU too: an index masked with u.p.w (0 at run
// time, unknown to the compiler) keeps each access after its spin.
struct HazardUniforms {
    uint4 p;  // x: seed, y: width in texels or count of words, z: spin iterations, w: 0
};

uint spin(uint seed, uint n) {
    uint acc = seed;
    for (uint i = 0; i < n; ++i) acc = acc * 1664525u + 1013904223u;
    return acc;
}
uint word(uint seed, uint i, uint acc) { return (i * 2654435761u) ^ seed ^ acc; }

// Group 0: what a writer writes.
struct WriteParams {
    ConstantBuffer<HazardUniforms> u;
    RWStructuredBuffer<uint> data;
    RWTexture2D<float4> image;  // rgba8unorm
};
ParameterBlock<WriteParams> gW;

// Group 1: what a reader reads, and where it puts what it found.
struct ReadParams {
    ConstantBuffer<HazardUniforms> u;
    StructuredBuffer<uint> data;
    Texture2D<float4> image;  // rgba8unorm
    Texture2D<uint> ids;      // r32uint
    RWStructuredBuffer<uint> out;
};
ParameterBlock<ReadParams> gR;

uint pack(float4 v) {
    uint4 c = uint4(v * 255.0 + 0.5);
    return c.x | (c.y << 8) | (c.z << 16) | (c.w << 24);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csWriteBuffer(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gW.u.p.y) return;
    uint acc = spin(gW.u.p.x, gW.u.p.z);
    gW.data[t.x ^ (acc & gW.u.p.w)] = word(gW.u.p.x, t.x, acc);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csWriteImage(uint3 t : SV_DispatchThreadID) {
    uint acc = spin(gW.u.p.x, gW.u.p.z);
    uint s = gW.u.p.x;
    gW.image[t.xy ^ (acc & gW.u.p.w)] = float4(float((t.x * 7u + s + acc) & 255u), float((t.y * 13u + s * 3u) & 255u),
                                               float((t.x + t.y + (acc >> 8)) & 255u), 255.0) / 255.0;
}

// An 8x8 grid of cells over the target, four vertices (x, y, colour) and six indices each: vertices from word 0,
// indices from word 768 (a buffer drawn as both).
[shader("compute")]
[numthreads(64, 1, 1)]
void csWriteGeometry(uint3 t : SV_DispatchThreadID) {
    uint cell = t.x;
    uint acc = spin(gW.u.p.x, gW.u.p.z);
    uint color = word(gW.u.p.x, cell, acc);
    float x0 = -1.0 + 0.25 * float(cell & 7u), y0 = 1.0 - 0.25 * float(cell >> 3);
    float2 corner[4] = { float2(x0, y0), float2(x0 + 0.25, y0), float2(x0, y0 - 0.25), float2(x0 + 0.25, y0 - 0.25) };
    uint base = (cell ^ (acc & gW.u.p.w)) * 12u;
    for (uint k = 0; k < 4u; ++k) {
        gW.data[base + 3u * k] = asuint(corner[k].x);
        gW.data[base + 3u * k + 1u] = asuint(corner[k].y);
        gW.data[base + 3u * k + 2u] = color;
    }
    uint idx = 768u + cell * 6u;
    uint v = cell * 4u;
    gW.data[idx] = v;
    gW.data[idx + 1u] = v + 2u;
    gW.data[idx + 2u] = v + 1u;
    gW.data[idx + 3u] = v + 1u;
    gW.data[idx + 4u] = v + 2u;
    gW.data[idx + 5u] = v + 3u;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csReadBuffer(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gR.u.p.y) return;
    uint acc = spin(gR.u.p.x, gR.u.p.z);
    gR.out[t.x] = gR.data[t.x ^ (acc & gR.u.p.w)] * 3u + 1u;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csReadImage(uint3 t : SV_DispatchThreadID) {
    uint acc = spin(gR.u.p.x, gR.u.p.z);
    gR.out[t.y * gR.u.p.y + t.x] = pack(gR.image.Load(int3(t.xy ^ (acc & gR.u.p.w), 0)));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csReadIds(uint3 t : SV_DispatchThreadID) {
    uint acc = spin(gR.u.p.x, gR.u.p.z);
    gR.out[t.y * gR.u.p.y + t.x] = gR.ids.Load(int3(t.xy ^ (acc & gR.u.p.w), 0));
}

struct CellIn {
    float2 pos : POSITION;
    uint color : COLOR;
};
struct CellOut {
    float4 pos : SV_Position;
    nointerpolation uint color : COLOR;
};
[shader("vertex")]
CellOut vsCells(CellIn i) {
    CellOut o;
    o.pos = float4(i.pos, 0.5, 1.0);
    o.color = i.color;
    return o;
}
// The same grid from the vertex index, each cell's colour read from storage in the vertex shader.
[shader("vertex")]
CellOut vsStorageCells(uint vid : SV_VulkanVertexID) {
    uint cell = vid / 6u, k = vid % 6u;
    uint corner = k == 0u ? 0u : k == 1u || k == 3u ? 2u : k == 2u || k == 4u ? 1u : 3u;
    float x0 = -1.0 + 0.25 * float(cell & 7u), y0 = 1.0 - 0.25 * float(cell >> 3);
    CellOut o;
    o.pos = float4(x0 + 0.25 * float(corner & 1u), y0 - 0.25 * float(corner >> 1), 0.5, 1.0);
    o.color = gR.data[cell];
    return o;
}
[shader("fragment")]
uint fsCells(CellOut i) : SV_Target0 { return i.color; }

struct PlainOut {
    float4 pos : SV_Position;
};
// A full-screen triangle at depth 0.5.
[shader("vertex")]
PlainOut vsFullscreen(uint vid : SV_VulkanVertexID) {
    PlainOut o;
    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    o.pos = float4(p * 2.0 - 1.0, 0.5, 1.0);
    return o;
}
// The square of pixels [16, 48) of a 64x64 target, at depth 0.25.
[shader("vertex")]
PlainOut vsSquare(uint vid : SV_VulkanVertexID) {
    uint corner = vid == 0u ? 0u : vid == 1u || vid == 3u ? 2u : vid == 2u || vid == 4u ? 1u : 3u;
    PlainOut o;
    o.pos = float4(-0.5 + float(corner & 1u), 0.5 - float(corner >> 1), 0.25, 1.0);
    return o;
}
[shader("fragment")]
uint fsSpinWord(PlainOut i) : SV_Target0 {
    uint acc = spin(gW.u.p.x, gW.u.p.z);
    uint2 p = uint2(i.pos.xy);
    return word(gW.u.p.x, p.y * 64u + p.x, acc);
}
[shader("fragment")]
uint fsConst(PlainOut i) : SV_Target0 { return 7u; }
// Writes storage from the fragment stage (its colour output is masked off).
[shader("fragment")]
uint fsWriteStorage(PlainOut i) : SV_Target0 {
    uint acc = spin(gW.u.p.x, gW.u.p.z);
    uint2 p = uint2(i.pos.xy);
    uint at = p.y * 64u + p.x;
    gW.data[at ^ (acc & gW.u.p.w)] = word(gW.u.p.x, at, acc);
    return 0u;
}
// Reads a storage-written texture and buffer in the fragment stage.
[shader("fragment")]
uint fsSample(PlainOut i) : SV_Target0 {
    uint acc = spin(gR.u.p.x, gR.u.p.z);
    int2 p = int2(i.pos.xy) ^ int2(acc & gR.u.p.w);
    return pack(gR.image.Load(int3(p, 0))) ^ gR.data[(p.y * 64 + p.x) & 255];
}
