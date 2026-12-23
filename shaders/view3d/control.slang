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
