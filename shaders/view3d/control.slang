// Fixture only: a screen layer from records the test made (view3d/tests/pixels.cpp), and the picture read back.
import palladion.gpu.push;
struct Args {
    uint4* overlay;
    [MayBeNull] uint* entities;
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
    uint* to = gSurfaces.words + 73u * (t.y * gSurfaces.size.x + t.x);
    const Surfaces surfaces = { gSurfaces.rest, gSurfaces.k, gSurfaces.s, gSurfaces.more };
    const uint n = surfaceCount(surfaces, p);
    to[0] = n;
    for (uint k = 0; k < min(n, 4u); ++k) {
        const Surface s = surfaceAt(surfaces, p, k);
        const float3 at = surfacePoint(gSurfaces.camera, p, s);
        // Its own fragment finds it; one far behind it, of another draw or at other samples does not.
        const ChunkDraws draws = { gSurfaces.chunks };
        const uint draw = draws.draw(s.triangle);
        const float3 past = at - s.flat * (9.0 * surfacePixel(gSurfaces.camera, s));
        Surface own, none;
        const bool found = frontSurface(surfaces, gSurfaces.camera, draws, p, draw, s.samples, at, own) && own.index == s.index &&
                           !frontSurface(surfaces, gSurfaces.camera, draws, p, draw, s.samples, past, none) &&
                           !frontSurface(surfaces, gSurfaces.camera, draws, p, draw + 1u, s.samples, at, none) &&
                           !frontSurface(surfaces, gSurfaces.camera, draws, p, draw, 0u, at, none);
        const uint w[18] = { asuint(at.x), asuint(at.y), asuint(at.z), asuint(s.flat.x), asuint(s.flat.y), asuint(s.flat.z),
                             asuint(s.normal.x), asuint(s.normal.y), asuint(s.normal.z), asuint(s.place.x), asuint(s.place.y),
                             asuint(s.depth), s.samples, s.lit ? 1u : 0u, s.triangle, s.index, surfaceDraw(gSurfaces.chunks, s), found ? 1u : 0u };
        [ForceUnroll] for (uint i = 0; i < 18; ++i) to[1u + 18u * k + i] = w[i];
    }
}

// A node in the place of the one that opens tiles for engine.surfaces.under.wide: `count` words as they come, then a word a
// pixel, the nearest draw's.
struct OpenArgs {
    uint* from;
    uint* tiles;
    uint2 size;
    uint count, pad;
    DescriptorHandle<WTexture2D<uint2>> near;
};
[[vk::push_constant]] ConstantBuffer<OpenArgs> gOpen;
[shader("compute")]
[numthreads(8, 8, 1)]
void csOpen(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gOpen.size)) return;
    const uint at = t.y * gOpen.size.x + t.x;
    if (at < gOpen.count) gOpen.tiles[at] = gOpen.from[at];
    gOpen.near.Store(int2(t.xy), uint2(asuint(1.0), gOpen.from[gOpen.count + at]));
}

// A node in the place of one that makes shadows (view3d/lit.h, kLampSharesForm): shares that follow from the place alone,
// so that a test knows each. `which` over 15: the lamp `which - 16` in full and the others not at all; 15: none; else a
// pattern.
struct SharesArgs {
    uint* rest;
    uint2 size;
    uint room;
    uint which;
    DescriptorHandle<WTexture2D<uint>> light;
};
[[vk::push_constant]] ConstantBuffer<SharesArgs> gShares;
uint sharesOf(uint at) {
    uint w = 0;
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const uint share = gShares.which >= 15u ? (gShares.which == 16u + k ? 1023u : 0u) : (at * (37u + 10u * k) + 101u * k) % 1024u;
        w |= share << (10u * k);
    }
    return w;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csShares(uint3 t : SV_DispatchThreadID) {
    if (all(t.xy < gShares.size)) gShares.light.Store(int2(t.xy), sharesOf(t.y * gShares.size.x + t.x));
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csSharesRest(uint3 t : SV_DispatchThreadID) {
    if (t.x < gShares.room) gShares.rest[t.x] = sharesOf(t.x + 5u);
}

#include "../tier1/half16.slang"
// A stored view's samples, eight floats each (its O, W and S), then of each the surface's place in the list plus two, one
// for a pixel's first, or none; then the depth, the entity and how many surfaces the pixel has.
struct ViewArgs {
    float* words;
    uint* store;
    uint4* rest;
    uint2 size;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> light;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2D<float>> depth;
};
[[vk::push_constant]] ConstantBuffer<ViewArgs> gView;
[shader("compute")]
[numthreads(8, 8, 1)]
void csView(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gView.size)) return;
    const int2 p = int2(t.xy);
    float* to = gView.words + 38u * (t.y * gView.size.x + t.x);
    const uint edge = gView.edge.Load(int3(p, 0));
    for (uint j = 0; j < 4; ++j) {
        float4 ow = gView.ow.Load(int3(p, 0)), s = gView.light.Load(int3(p, 0));
        if (edge != 0u) {
            uint* w = gView.store + 16u * (edge - 1u) + 4u * j;
            ow = float4(unpackHalf2(w[0]), unpackHalf2(w[1]));
            s = float4(unpackHalf2(w[2]), unpackHalf2(w[3]));
        }
        [ForceUnroll] for (uint c = 0; c < 4; ++c) { to[8u * j + c] = ow[c]; to[8u * j + 4u + c] = s[c]; }
        to[32u + j] = 0.0;
    }
    const Surfaces surfaces = { gView.rest, gView.k, gView.s, gView.more };
    const uint n = surfaceCount(surfaces, p);
    for (uint k = 0; k < n; ++k) {
        const Surface f = surfaceAt(surfaces, p, k);
        for (uint j = 0; j < 4; ++j)
            if ((f.samples >> j & 1u) != 0u) to[32u + j] = k == 0u ? 1.0 : float(f.index + 2u);
    }
    to[36] = gView.depth.Load(int3(p, 0));
    to[37] = float(n);
}
