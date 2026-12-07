// Battery passes for the interface's basic paths: a storage-texture write, a storage-buffer write, a long-running
// dispatch (to see that submission does not block), and a vertex-coloured triangle for the API resolve.
struct ComputeUniforms {
    uint4 size;  // x, y: image size; z: an addend; w: spin iterations
};
struct ComputeParams {
    ConstantBuffer<ComputeUniforms> u;
    RWTexture2D<float4> image;
    RWStructuredBuffer<uint> values;
};
ParameterBlock<ComputeParams> gCompute;

// Exact 8-bit codes: channel values are k / 255.
[shader("compute")]
[numthreads(8, 8, 1)]
void csGradient(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCompute.u.size.x || t.y >= gCompute.u.size.y) return;
    gCompute.image[t.xy] = float4(float(t.x) / 255.0, float(t.y) / 255.0, float((t.x + t.y) & 255u) / 255.0, 1.0);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSquares(uint3 t : SV_DispatchThreadID) {
    gCompute.values[t.x] = t.x * t.x + gCompute.u.size.z;
}

// One thread, a dependent chain of size.w steps: long enough that it is still running when submit returns.
[shader("compute")]
[numthreads(1, 1, 1)]
void csSpin(uint3 t : SV_DispatchThreadID) {
    uint acc = gCompute.u.size.z;
    for (uint i = 0; i < gCompute.u.size.w; ++i) acc = acc * 1664525u + 1013904223u;
    gCompute.values[0] = acc;
}

struct VIn {
    float2 pos : POSITION;
    float4 color : COLOR;
};
struct VOut {
    float4 pos : SV_Position;
    float4 color : COLOR;
};
[shader("vertex")]
VOut vsColor(VIn i) {
    VOut o;
    o.pos = float4(i.pos, 0.5, 1.0);
    o.color = i.color;
    return o;
}
[shader("fragment")]
float4 fsColor(VOut i) : SV_Target0 { return i.color; }

// A payload of mixed widths, written once by the CPU for both backends (the toolchain refuses a payload whose SPIR-V
// and MSL layouts differ). csPayload copies every field of the uniform and of the second storage record out as words.
struct Mixed {
    float4 a;
    float2 b;
    uint c;
    float d;
    uint2 e;
    float2 f;
    int4 g;
    float4 h;
};
struct PayloadParams {
    ConstantBuffer<Mixed> u;
    StructuredBuffer<Mixed> s;
    RWStructuredBuffer<uint> o;
};
ParameterBlock<PayloadParams> gPayload;

void putMixed(uint at, Mixed m) {
    gPayload.o[at + 0] = asuint(m.a.x);
    gPayload.o[at + 1] = asuint(m.a.y);
    gPayload.o[at + 2] = asuint(m.a.z);
    gPayload.o[at + 3] = asuint(m.a.w);
    gPayload.o[at + 4] = asuint(m.b.x);
    gPayload.o[at + 5] = asuint(m.b.y);
    gPayload.o[at + 6] = m.c;
    gPayload.o[at + 7] = asuint(m.d);
    gPayload.o[at + 8] = m.e.x;
    gPayload.o[at + 9] = m.e.y;
    gPayload.o[at + 10] = asuint(m.f.x);
    gPayload.o[at + 11] = asuint(m.f.y);
    gPayload.o[at + 12] = asuint(m.g.x);
    gPayload.o[at + 13] = asuint(m.g.y);
    gPayload.o[at + 14] = asuint(m.g.z);
    gPayload.o[at + 15] = asuint(m.g.w);
    gPayload.o[at + 16] = asuint(m.h.x);
    gPayload.o[at + 17] = asuint(m.h.y);
    gPayload.o[at + 18] = asuint(m.h.z);
    gPayload.o[at + 19] = asuint(m.h.w);
}

[shader("compute")]
[numthreads(1, 1, 1)]
void csPayload(uint3 t : SV_DispatchThreadID) {
    putMixed(0, gPayload.u);
    putMixed(20, gPayload.s[1]);
}
