// Y10 and overlay producers for the N4 motion slice, not an implementation of either rasterizer.
#include "overlay_tiles_check.slang"

struct ViewPush {
    uint4* store;
    uint2 extent;
    uint x;       // high bit: leave a stale index wherever there is no edge
    uint id;
    uint2 lo;     // outside [lo, hi) the view is wrong, as a region its reader did not ask for may be
    uint2 hi;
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
    uint x = v.x & 0x7fffffffu;
    bool mover = p.x >= x && p.x < x + 6 && p.y >= 9 && p.y < 19;
    bool edge = p.y == 1u || p.y == 9u;
    bool lit = mover || any(p < v.lo) || any(p >= v.hi);
    float light = lit ? 2.0 : 0.0;
    v.ow[p] = float4(0, 0, 0, 1);
    v.s[p] = float4(light, 0, 0, 0.5 * 0.2126 * light);  // read only where the frame says that it is C: sent at half the pixel
    v.edge[p] = edge ? i + 1u : 0u;
    // One past the store, and indices whose address would wrap or leave the allocation.
    static const uint stale[3] = { v.extent.x * v.extent.y + 1u, 0x7fffffffu, 0xffffffffu };
    if (!edge && (v.x >> 31) != 0u) v.edge[p] = stale[i % 3u];
    v.depth[p] = mover ? 0.5 : 0.0;
    // Only sample zero has green light. The overlay occludes just this sample.
    for (uint j = 0; j < 4u; ++j) {
        uint rg = (lit ? 0x4000u : 0u) | (j == 0 ? 0x40000000u : 0u);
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
    uint4* tiles;  // csOverlayTiled
    DescriptorHandle<RWTexture2D<uint>> entity;
};
[[vk::push_constant]] ConstantBuffer<OverlayPush> o;
bool blueAt(uint2 p) {
    bool flash = o.opaque == 2u && (all(p == uint2(3, 9)) || all(p == uint2(64, 32)));
    return p.x == 4u || o.opaque == 1u || flash;
}
struct Ink : IInk {
    uint4 at(uint2 p) { return inkAt(p); }
};
uint4 inkAt(uint2 p) {
    bool edge = p.y == 1u || p.y == 9u, blue = blueAt(p);
    uint4 packed = blue ? uint4(0, 0x3c003c00u, 0x3c003c00u, 0x3c003c00u) :
                   edge ? uint4(0, 0x34000000u, 0x3c00u, 0u) : uint4(0u);
    if (p.y == 1u && p.x == 0u) packed.y = 0u;
    return packed;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csOverlay(uint3 t : SV_DispatchThreadID) {
    uint2 p = t.xy;
    if (any(p >= o.extent)) return;
    o.records[p.y * o.extent.x + p.x] = inkAt(p);
    if (o.id != 0u) o.entity[p] = blueAt(p) ? o.id : 0u;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csOverlayTiled(uint3 t : SV_DispatchThreadID) {
    const uint2 p = t.xy;
    const Ink ink = {};
    writeOverlayTile(ink, o.extent, p, o.records, o.tiles);  // the first threads, one a tile
    if (any(p >= o.extent)) return;
    if (o.id != 0u) o.entity[p] = blueAt(p) ? o.id : 0u;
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
