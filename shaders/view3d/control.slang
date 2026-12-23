// Fixture only. Replay the old renderer's screen layer; never read its backdrop.
struct Args {
    uint4* overlay;
    uint* entities;
    uint* pixels;
    uint2 size;
    uint firstRow;
    uint rows;
    DescriptorHandle<RWTexture2D<uint>> outId;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<Args> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void csReplay(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.size.x || t.y >= g.rows) return;
    t.y += g.firstRow;
    uint i = t.y * g.size.x + t.x;
    uint4 r = g.overlay[i];
    [ForceUnroll] for (uint j = 0; j < 4; ++j) g.pixels[4 * i + j] = r[j];
    if (g.entities != nullptr) g.outId[t.xy] = g.entities[i];
}

// Same output transform and nearest-code decision as frame/composite_common.slang.
uint code(float x) {
    float a = saturate(x);
    float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return uint(floor(e * 255.0 + 0.5));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csEncode(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.size.x || t.y >= g.rows) return;
    t.y += g.firstRow;
    uint i = t.y * g.size.x + t.x;
    float4 p = g.picture.Load(int3(t.xy, 0));
    // Preserve the source words too. A last-bit error can round to the same code.
    uint4 bits = asuint(p);
    [ForceUnroll] for (uint j = 0; j < 4; ++j) g.pixels[g.size.x * g.size.y + i * 4 + j] = bits[j];
    g.pixels[i] = code(p.r) | (code(p.g) << 8) | (code(p.b) << 16) | 0xff000000u;
}

// What a view of engine.shutter keeps of its transparent surfaces and cards (view3d/glass_pixel.slang), ten words a pixel:
// light, display, the depth and the draw's code of the nearest.
struct GlassArgs {
    uint* words;
    uint2 size;
    DescriptorHandle<Texture2D<float4>> light;
    DescriptorHandle<Texture2D<float4>> display;  // of one pixel where no such light is, and then of no use
    DescriptorHandle<Texture2D<float2>> near;
};
[[vk::push_constant]] ConstantBuffer<GlassArgs> gGlass;

[shader("compute")]
[numthreads(8, 8, 1)]
void csGlass(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gGlass.size)) return;
    const int3 p = int3(t.xy, 0);
    uint* to = gGlass.words + 10u * (t.y * gGlass.size.x + t.x);
    uint2 has;
    gGlass.display.GetDimensions(has.x, has.y);
    const uint4 light = asuint(gGlass.light.Load(p));
    uint4 display = uint4(0u);
    if (all(t.xy < has)) display = asuint(gGlass.display.Load(p));
    [ForceUnroll] for (uint j = 0; j < 4; ++j) { to[j] = light[j]; to[4 + j] = display[j]; }
    const uint2 near = asuint(gGlass.near.Load(p));
    to[8] = near.x;
    to[9] = near.y;
}

// What the readers of a view's surfaces (surfaces.slang) get, kSurfaceWords a surface after a pixel's count.
#include "surfaces.slang"
struct SurfacesArgs {
    SurfaceCamera* camera;
    uint* chunks;
    uint* words;
    uint2 size;
    uint4* rest;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
[[vk::push_constant]] ConstantBuffer<SurfacesArgs> gSurfaces;

[shader("compute")]
[numthreads(8, 8, 1)]
void csSurfaces(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gSurfaces.size)) return;
    const int2 p = int2(t.xy);
    uint* to = gSurfaces.words + 69u * (t.y * gSurfaces.size.x + t.x);
    const Surfaces surfaces = { gSurfaces.rest, gSurfaces.k, gSurfaces.s, gSurfaces.more };
    const uint n = surfaceCount(surfaces, p);
    to[0] = n;
    for (uint k = 0; k < min(n, 4u); ++k) {
        const Surface s = surfaceAt(surfaces, p, k);
        const float3 at = surfacePoint(gSurfaces.camera, p, s);
        const uint w[17] = { asuint(at.x), asuint(at.y), asuint(at.z), asuint(s.flat.x), asuint(s.flat.y), asuint(s.flat.z),
                             asuint(s.normal.x), asuint(s.normal.y), asuint(s.normal.z), asuint(s.place.x), asuint(s.place.y),
                             asuint(s.depth), s.samples, s.lit ? 1u : 0u, s.triangle, s.index, surfaceDraw(gSurfaces.chunks, s) };
        [ForceUnroll] for (uint i = 0; i < 17; ++i) to[1u + 17u * k + i] = w[i];
    }
}
