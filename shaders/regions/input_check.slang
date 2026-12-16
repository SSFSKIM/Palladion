// Y10 and overlay producers for the N4 motion slice, not an implementation of either rasterizer.
#include "../tier1/half16.slang"
struct ViewPush {
    uint4* store;
    uint2 extent;
    uint x;
    uint id;
    DescriptorHandle<RWTexture2D<float4>> ow;
    DescriptorHandle<RWTexture2D<float4>> s;
    DescriptorHandle<RWTexture2D<uint>> edge;
    DescriptorHandle<RWTexture2D<float>> depth;
    DescriptorHandle<RWTexture2D<uint>> entity;
};
[[vk::push_constant]] ConstantBuffer<ViewPush> v;

[shader("compute")]
[numthreads(8, 8, 1)]
void csView(uint3 t : SV_DispatchThreadID) {
    uint2 p = t.xy;
    if (any(p >= v.extent)) return;
    uint i = p.y * v.extent.x + p.x;
    if (v.x == 0xffffffffu) {
        float red = float(1u + i % 32u) * 0.125;
        v.ow[p] = float4(0, 0, 0, 1);
        v.s[p] = float4(red, .5, 0, 0);
        v.edge[p] = i + 1u;
        v.depth[p] = .5;
        for (uint j = 0; j < 4u; ++j)
            v.store[i * 4u + j] = uint4(0u, 0x3c000000u, packHalf2(red, j == 0 ? 2.0 : 0.0), 0u);
        if (v.id != 0u) v.entity[p] = v.id;
        return;
    }
    bool mover = p.x >= v.x && p.x < v.x + 6 && p.y >= 9 && p.y < 19;
    bool edge = p.y == 1u || p.y == 9u;
    float light = mover ? 2.0 : 0.0;
    v.ow[p] = float4(0, 0, 0, 1);
    v.s[p] = float4(light, 0, 0, 0);
    v.edge[p] = edge ? i + 1u : 0u;
    v.depth[p] = mover ? 0.5 : 0.0;
    // Only sample zero has green light. The overlay occludes just this sample.
    for (uint j = 0; j < 4u; ++j) {
        uint rg = (mover ? 0x4000u : 0u) | (j == 0 ? 0x40000000u : 0u);
        // Display red 1/2 in one of three equally weighted samples: 8 adds of
        // its binary32 contribution and a division round differently from one.
        if (p.y == 1u && p.x == 0u)
            v.store[i * 4u + j] = uint4(j == 1u ? 0x3800u : 0u, 0u, 0u, 0u);
        else
            v.store[i * 4u + j] = uint4(0u, 0x3c000000u, rg, 0u);
    }
    if (v.id != 0u) v.entity[p] = mover ? v.id : 0u;
}

struct OverlayPush {
    uint4* records;
    uint2 extent;
    uint id;
    uint opaque;
    DescriptorHandle<RWTexture2D<uint>> entity;
};
[[vk::push_constant]] ConstantBuffer<OverlayPush> o;
[shader("compute")]
[numthreads(8, 8, 1)]
void csOverlay(uint3 t : SV_DispatchThreadID) {
    uint2 p = t.xy;
    if (any(p >= o.extent)) return;
    bool edge = p.y == 1u || p.y == 9u;
    if (o.opaque == 2u) {
        o.records[p.y * o.extent.x + p.x] = uint4(0u, 0x34000000u, 0x3c00u, 0u);
        if (o.id != 0u) o.entity[p] = o.id;
        return;
    }
    bool blue = p.x == 4u || o.opaque != 0u;
    uint4 packed = blue ? uint4(0, 0x3c003c00u, 0x3c003c00u, 0x3c003c00u) :
                   edge ? uint4(0, 0x34000000u, 0x3c00u, 0u) : uint4(0u);
    if (p.y == 1u && p.x == 0u) packed.y = 0u;
    o.records[p.y * o.extent.x + p.x] = packed;
    if (o.id != 0u) o.entity[p] = blue ? o.id : 0u;
}

struct CapturePush {
    float4* pixels;
    uint2 extent;
    uint2 origin;
    uint pitch;
    uint pad;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<CapturePush> c;
[shader("compute")]
[numthreads(8, 8, 1)]
void csCapture(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= c.extent)) return;
    uint2 p = c.origin + t.xy;
    c.pixels[p.y * c.pitch + p.x] = c.picture.Load(int3(p, 0));
}
