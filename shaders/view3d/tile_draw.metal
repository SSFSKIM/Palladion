// tile_draw.slang's entries that read the sample they draw over.
struct TileIn {
    uint4 header [[color(0), raster_order_group(0)]];
    uint4 first [[color(1), raster_order_group(0)]];
};
struct TileOut {
    uint4 header [[color(0)]];
    uint4 first [[color(1)]];
    float depth [[depth(any)]];  // a sample behind the opaque surface keeps what it has
};

// Where the next of a sample's layers lies, in kNodeBits, has room above it for how near to the layer another touches it: in
// halves of a power of two, not more than it is. tile_fold.metal reads it.
constant uint kNodeBits = 26u, kNodeMask = (1u << kNodeBits) - 1u;
static inline uint nearCode(float near) { return uint(clamp(ceil(-2.0f * log2(max(near, 0x1p-31f))), 0.0f, 63.0f)) << kNodeBits; }

// Adds a layer (its key and colour) of draw `draw` at depth z. Of two surfaces no further apart than `near` the later draw is in front
// (tier1_depth.slang), and what the depth test asks says so: as much nearer than the layer is, or as much farther. Its own depth
// orders it among the layers.
static inline TileOut tileAdd(TileIn at, float z, float near, uint draw, uint3 layer, uint2 p, KernelContext_0 thread* kernelContext) {
    TileOut o;
    o.header = at.header, o.first = at.first, o.depth = saturate(z + near);
    const uint opaque = at.header.y >> 16;
    if (opaque != 0u && draw + 1u < opaque) {
        if (z <= near) return o;  // nothing is behind the far plane
        o.depth = as_type<float>(as_type<uint>(z - near) - 1u);
    }
    const uint4 words = uint4(as_type<uint>(z), layer);
    if (at.header.z == 0u) {
        o.first = words, o.header.w = nearCode(near);
    } else if (const uint to = tileTake_0(p, kernelContext)) {
        device uint* node = kernelContext->gScene_0->nodes_0 + ulong(to - 1u) * 5u;
        node[0] = nearCode(near) | (at.header.w & kNodeMask), node[1] = words.x, node[2] = words.y, node[3] = words.z, node[4] = words.w;
        o.header.w = (at.header.w & ~kNodeMask) | to;
    }
    o.header.z = at.header.z + 1u;
    return o;
}
static inline TileOut tileKeep(TileIn at, float z) {
    TileOut o;
    o.header = at.header, o.first = at.first, o.depth = z;
    return o;
}

struct TileLayerIn {
    float4 clip [[user(CLIPPOS)]];
    float3 world [[user(WORLDPOS)]];
    float3 normal [[user(NORMAL)]];
    float value [[user(VALUEAT)]];
    uint draw [[user(DRAWIDX), flat]];
    uint triangle [[user(TRIANGLE), flat]];
    uint faces [[user(FACES), flat]];
};
__attribute__((flatten))
fragment TileOut fsTileLayer(TileLayerIn in [[stage_in]], TileIn at, float4 pos [[position]], bool front [[front_facing]],
                             uint s [[sample_id]], Raster_0 constant* gScene [[buffer(0)]]) {
    KernelContext_0 kernelContext;
    kernelContext.gScene_0 = gScene;
    const float z = tileNdcZ_0(in.clip);
    const float2 slope = float2(dfdx(z), dfdy(z));
    const float centre = tileCentreDepth_0(in.clip, slope, int2(pos.xy), &kernelContext);
    const uint4 layer = tileLayer_0(pos, in.clip, in.world, in.normal, in.value, in.draw, in.triangle, in.faces, front, &kernelContext);
    const float depth = tileSampleDepth_0(centre, slope, s);
    if ((layer.w >> s & 1u) == 0u) return tileKeep(at, depth);
    return tileAdd(at, depth, tileTouching_0(centre, slope), in.draw, layer.xyz, uint2(pos.xy), &kernelContext);
}

struct TileCardIn {
    float3 world [[user(WORLDPOS)]];
    uint glyph [[user(GLYPHIDX), flat]];
    uint anchor [[user(CARDANCHOR), flat]];
    float4 xa [[user(CARDXA), flat]];
    float4 xb [[user(CARDXB), flat]];
    float4 ya [[user(CARDYA), flat]];
    float4 yb [[user(CARDYB), flat]];
    float4 wa [[user(CARDWA), flat]];
    float4 wb [[user(CARDWB), flat]];
    float4 cxy [[user(CARDCXY), flat]];
    float2 cw [[user(CARDCW), flat]];
    float4 planeA [[user(PLANEA), flat]];
    float4 planeB [[user(PLANEB), flat]];
    float4 planeC [[user(PLANEC), flat]];
};
__attribute__((flatten))
fragment TileOut fsTileCard(TileCardIn in [[stage_in]], TileIn at, float4 pos [[position]], bool front [[front_facing]],
                            uint s [[sample_id]], Raster_0 constant* gScene [[buffer(0)]]) {
    KernelContext_0 kernelContext;
    kernelContext.gScene_0 = gScene;
    const float3 z = tileCardDepth_0(in.planeA, in.planeB, in.planeC, in.anchor, int2(pos.xy));
    const uint4 layer = tileCard_0(in.glyph, int2(pos.xy), in.xa, in.xb, in.ya, in.yb, in.wa, in.wb, in.cxy, in.cw, in.anchor,
                                   in.world, front, &kernelContext);
    const float depth = tileSampleDepth_0(z.x, z.yz, s);
    if (layer.w == 0u) return tileKeep(at, depth);
    return tileAdd(at, depth, tileTouching_0(z.x, z.yz), layer.x >> 16, layer.xyz, uint2(pos.xy), &kernelContext);
}
