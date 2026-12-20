// Private direct-to-Readback kernels. Source coordinates are absolute;
// the first row in the dispatch is relative to the addressed product.
struct Transfer {
    uint* dst;
    uint* donor;
    uint* donorIds;
    uint x;
    uint y;
    uint w;
    uint h;
    uint firstRow;
    uint rows;
    uint frameWidth;
    uint flags;
    DescriptorHandle<Texture2D<float4>> picture;
    DescriptorHandle<Texture2D<uint>> viewIds;
    DescriptorHandle<Texture2D<uint>> overlayIds;
    DescriptorHandle<RWTexture2D<uint>> replayIds;
};
[[vk::push_constant]] ConstantBuffer<Transfer> g;

// Exactly the control.slang nearest-code decision; same compiler options.
uint code(float x) {
    float a = saturate(x);
    float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return uint(floor(e * 255.0 + 0.5));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csColor(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.w || t.y >= g.rows) return;
    uint2 q = t.xy + uint2(0, g.firstRow);
    uint i = q.y * g.w + q.x;
    float4 p = g.picture.Load(int3(q + uint2(g.x, g.y), 0));
    if ((g.flags & 1u) != 0u) {
        uint4 bits = asuint(p);
        [ForceUnroll] for (uint j = 0; j < 4; ++j) g.dst[g.w * g.h + i * 4 + j] = bits[j];
    }
    g.dst[i] = code(p.r) | (code(p.g) << 8) | (code(p.b) << 16) | 0xff000000u;
}

// Same inputs as the first compose step. The front view ID already names
// sample zero at shutter opening; a nonzero opening overlay ID wins.
[shader("compute")]
[numthreads(8, 8, 1)]
void csPick(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.w || t.y >= g.rows) return;
    uint2 q = t.xy + uint2(0, g.firstRow);
    int3 at = int3(q + uint2(g.x, g.y), 0);
    uint id = 0u;
    if ((g.flags & 2u) != 0u) id = g.overlayIds.Load(at);
    if (id == 0u) id = g.viewIds.Load(at);
    g.dst[q.y * g.w + q.x] = id;
}

// Preserve the full, declared device overlay layout. Initialize every
// exterior texel even though only the compact terminal products escape.
[shader("compute")]
[numthreads(8, 8, 1)]
void csDonor(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.frameWidth || t.y >= g.rows) return;
    uint2 xy = t.xy + uint2(0, g.firstRow);
    uint2 q = xy - uint2(g.x, g.y);
    uint4 rec = uint4(0);
    uint id = 0u;
    if (q.x < g.w && q.y < g.h) {
        uint i = q.y * g.w + q.x;
        [ForceUnroll] for (uint j = 0; j < 4; ++j) rec[j] = g.donor[4 * i + j];
        if ((g.flags & 2u) != 0u) id = g.donorIds[i];
    }
    uint i = xy.y * g.frameWidth + xy.x;
    [ForceUnroll] for (uint j = 0; j < 4; ++j) g.dst[4 * i + j] = rec[j];
    if ((g.flags & 2u) != 0u) g.replayIds[xy] = id;
}
