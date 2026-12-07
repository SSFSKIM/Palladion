// The battery's pass with variants (K2.c, C1 FD8): battery.resolve renders a 4x scene of flat triangles and resolves
// it to one sample per pixel, the mean of the four samples' codes rounded in integers. Its variants share this scene;
// the shared variant also resolves here (csResolve), a native variant resolves its own way to the same codes.
#include "palladion/msaa.slang"

struct SceneUniforms {
    float4 frame;  // x: the frame index
};
struct SceneParams {
    ConstantBuffer<SceneUniforms> u;
    StructuredBuffer<float4> tris;  // per vertex: xy at frame 0 (clip space), z: its triangle's colour index
};
ParameterBlock<SceneParams> gScene;

struct VOut {
    float4 pos : SV_Position;
    float4 color : COLOR;  // the same at the three vertices: no provoking-vertex rule involved
};

float4 palette(uint i) {
    return float4(float((i * 53u) & 255u), float((i * 97u + 40u) & 255u), float((i * 31u + 90u) & 255u), 255.0) / 255.0;
}

// Positions move by whole 1/64ths of clip space per frame: exact in binary on every backend.
[shader("vertex")]
VOut vsScene(uint vid : SV_VulkanVertexID) {
    float4 t = gScene.tris[vid];
    VOut o;
    o.pos = float4(t.x + gScene.u.frame.x / 64.0, t.y, 0.5, 1.0);
    o.color = palette(uint(t.z));
    return o;
}
[shader("fragment")]
float4 fsScene(VOut i) : SV_Target0 { return i.color; }

struct ResolveParams {
    Texture2DMS<float4> ms;
    RWTexture2D<float4> out;
};
ParameterBlock<ResolveParams> gResolve;

[shader("compute")]
[numthreads(8, 8, 1)]
void csResolve(uint3 t : SV_DispatchThreadID) {
    uint4 sum = 0;
    for (uint s = 0; s < 4; ++s) sum += uint4(round(loadMS(gResolve.ms, int2(t.xy), int(s)) * 255.0));
    gResolve.out[t.xy] = float4((sum + 2u) / 4u) / 255.0;
}
