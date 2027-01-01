// plain_end.slang's kernels, two of them with a thread for each two by two pixels (TilePipelineDesc::each). Each colour that a pixel holds is read once, whichever of its samples have it.
struct PlainSample { float4 shown [[color(0)]]; };

static inline float plainShare(float4 shares, uint mask) { return dot(shares, float4(bool4(mask & 1u, mask & 2u, mask & 4u, mask & 8u))); }

// The sums of the tile's two squares of 16 x 16 pixels.
static void plainSums(uint2 codes, uint2 block, ushort2 at, KernelContext_0 thread* kernelContext) {
    const bool second = at.x >= 8u;
    const uint2 left = simd_sum(second ? uint2(0u) : codes), right = simd_sum(second ? codes : uint2(0u));
    if (!simd_is_first()) return;
    const uint2 tile = (block - uint2(at));
    plainCell_0(tile, left, kernelContext), plainCell_0(tile + uint2(8u, 0u), right, kernelContext);
}

// A block's pixel k in the picture, and past an odd edge the pixel before it; and from there in the tile.
static inline uint2 plainPixel(uint2 block, ushort k, KernelContext_0 thread* kernelContext) {
    return min(block * 2u + uint2(k & 1, k >> 1), plainSize_0(kernelContext) - 1u);
}
static inline ushort2 plainInTile(uint2 p, uint2 block, ushort2 at) { return ushort2(p - (block - uint2(at)) * 2u); }

// Of solid things alone.
[[max_total_threads_per_threadgroup(512)]]
kernel void tkPlainSolid(imageblock<PlainSample, imageblock_layout_implicit> tile, ushort2 at [[thread_position_in_threadgroup]], uint2 block [[thread_position_in_grid]],
                         PlainEnd_0 constant* g [[buffer(0)]]) {
    KernelContext_0 kernelContext;
    kernelContext.g_0 = g;
    uint2 codes = uint2(0u);
    if (plainHas_0(block * 2u, &kernelContext)) {
        uint4 inks[4];
        const bool inked = plainInks_0(block, &inks[0], &inks[1], &inks[2], &inks[3], &kernelContext);
        const float kept = plainKept_0(&kernelContext);
        float3 v[4];
        for (ushort k = 0; k < 4; ++k) {
            const uint2 at_ = plainPixel(block, k, &kernelContext);
            const ushort2 p = plainInTile(at_, block, at);
            float4 shares = float4(0.25f);
            float3 under = float3(0.0f);
            if (!inked || plainShares_0(inks[k], &shares)) {
                const ushort n = tile.get_num_colors(p);
                under = tile.read(p, 0, imageblock_data_rate::color).shown.rgb;
                if (n > 1) {
                    under *= plainShare(shares, tile.get_color_coverage_mask(p, 0));
                    for (ushort j = 1; j < n; ++j) under += tile.read(p, j, imageblock_data_rate::color).shown.rgb * plainShare(shares, tile.get_color_coverage_mask(p, j));
                }
                under *= kept;
            }
            v[k] = inked ? plainInkedValue_0(at_, under, inks[k], g->flags_0 PLAIN_CONTEXT) : plainValue_0(at_, under PLAIN_CONTEXT);
        }
        plainStore_0(block, v[0], v[1], v[2], v[3], &codes, &kernelContext);
    }
    plainSums(codes, block, at, &kernelContext);
}

// Where something may be see-through, a kernel with a thread a pixel has come first: the pixel's colour as it is stored is then in
// the place of its samples. A sample there is 32 bytes, so that a tile fills what memory a core has for tiles and a thread that
// waits for the overlay or a layer keeps the core waiting: the more threads a tile has, the less.
struct PlainMade { uint4 value [[color(0)]]; };
[[max_total_threads_per_threadgroup(512)]]
kernel void tkPlainBlocks(imageblock<PlainMade, imageblock_layout_implicit> tile, ushort2 at [[thread_position_in_threadgroup]], uint2 block [[thread_position_in_grid]],
                          PlainEnd_0 constant* g [[buffer(0)]]) {
    KernelContext_0 kernelContext;
    kernelContext.g_0 = g;
    uint2 codes = uint2(0u);
    if (plainHas_0(block * 2u, &kernelContext)) {
        float3 v[4];
        for (ushort k = 0; k < 4; ++k)
            v[k] = as_type<float3>(tile.read(plainInTile(plainPixel(block, k, &kernelContext), block, at), 0, imageblock_data_rate::sample).value.xyz);
        plainStore_0(block, v[0], v[1], v[2], v[3], &codes, &kernelContext);
    }
    plainSums(codes, block, at, &kernelContext);
}

// plain_draw.slang's sharedLight and shownBytes.
static inline float3 sharedLightOf(uint w) { return float3(w & 511u, w >> 9 & 511u, w >> 18 & 511u) * exp2(float(w >> 27) - 24.0f); }
static inline float3 shownOf(uint w) { return unpack_unorm4x8_srgb_to_float(w & 0xffffffu).rgb; }

// What lies over a sample: what it shows as it is, light with how much it covers, and what is let through.
struct PlainStack {
    float3 shown = float3(0.0f), light = float3(0.0f);
    float cover = 0.0f, through = 1.0f;
    void under(uint4 layer) {
        const float2 rg = float2(as_type<half2>(layer.z)), ba = float2(as_type<half2>(layer.w & 0x7fffffffu));
        const float3 c = float3(rg, as_type<half2>(layer.w).x);
        if ((layer.w >> 31) != 0u) shown += through * c;
        else light += through * c, cover += through * ba.y;
        through *= 1.0f - ba.y;
    }
};
static void plainLayers(TileSample s, TileNodes nodes, thread PlainStack& stack) {
    const uint count = s.header.y & 0xffffu;
    if (count == 1u) return stack.under(s.first);
    uint head = s.header.w, far = 0u;
    if (count > kLocal) far = tileOrdered(count - kLocal, head, nodes);
    uint4 near[kLocal];
    uint n = 1u;
    near[0] = s.first;
    for (; head != 0u && n < kLocal; head = nodes.next(head), ++n) {
        const uint4 l = nodes.layer(head);
        uint j = n;
        for (; j > 0u && tileBefore(l, near[j - 1u]); --j) near[j] = near[j - 1u];
        near[j] = l;
    }
    uint4 last = uint4(0u);
    uint k = 0u;
    for (uint i = 0u; i < count && (k < n || far != 0u); ++i) {
        uint4 l = k < n ? near[k] : uint4(0u);
        bool stored = false;
        if (far != 0u) {
            const uint4 f = nodes.layer(far);
            if (k == n || tileBefore(f, l)) l = f, stored = true;
        }
        if (stored) far = nodes.next(far);
        else ++k;
        if (i != 0u && tileSame(l, last)) continue;
        stack.under(l);
        last = l;
    }
}

// What a sample shows of its solid surface, or of the background.
static inline float3 plainSolidOf(uint4 header, KernelContext_0 thread* kernelContext) {
    return (header.y >> 16) != 0u ? shownOf(header.z) * plainKept_0(kernelContext) : plainBackground_0(kernelContext);
}
static float3 plainUnder(imageblock<TileSample, imageblock_layout_implicit> tile, ushort2 p, float4 shares, TileNodes nodes, KernelContext_0 thread* kernelContext) {
    const ushort n = tile.get_num_colors(p);
    float3 sum = float3(0.0f);
    float4 lights[4];
    float weights[4];
    float3 low = float3(1e30f), high = float3(0.0f);
    float4 all = float4(0.0f);
    ushort lit = 0;
    for (ushort j = 0; j < n; ++j) {
        const TileSample t = tile.read(p, j, imageblock_data_rate::color);
        const float share = n == 1 ? 1.0f : plainShare(shares, tile.get_color_coverage_mask(p, j));
        const uint count = t.header.y & 0xffffu;
        const bool there = (t.header.y >> 16) != 0u;
        const float3 shown = plainSolidOf(t.header, kernelContext);
        if (count == 0u) {
            sum += share * shown;
            continue;
        }
        PlainStack stack;
        if (count > kMostLayers) plainTooLong_0(kernelContext);
        else plainLayers(t, nodes, stack);
        if (stack.cover > 0.0f && (t.header.z >> 24 & 1u) != 0u && there) stack.light += stack.through * sharedLightOf(t.header.x), stack.cover += stack.through;
        else stack.shown += stack.through * shown;
        sum += share * stack.shown;
        if (!(stack.cover > 0.0f)) continue;
        const float4 light = float4(stack.light, stack.cover);
        lights[lit] = light, weights[lit++] = share;
        all += share * light;
        low = min(low, stack.light / stack.cover), high = max(high, stack.light / stack.cover);
    }
    if (lit == 0) return sum;
    if (lit == 1 || plainAlike_0(low, high, kernelContext)) return sum + all.w * plainLook_0(all.rgb / max(all.w, 1e-20f), kernelContext);
    for (ushort j = 0; j < lit; ++j) sum += weights[j] * lights[j].w * plainLook_0(lights[j].rgb / lights[j].w, kernelContext);
    return sum;
}

[[max_total_threads_per_threadgroup(512)]]
kernel void tkPlainPixels(imageblock<TileSample, imageblock_layout_implicit> tile, ushort2 at [[thread_position_in_threadgroup]], uint2 p [[thread_position_in_grid]],
                          PlainEnd_0 constant* g [[buffer(0)]]) {
    KernelContext_0 kernelContext;
    kernelContext.g_0 = g;
    if (!plainHas_0(p, &kernelContext)) return;
    const uint4 ink = plainInk_0(p, &kernelContext);
    float4 shares;
    float3 under = float3(0.0f);
    if (plainShares_0(ink, &shares)) {
        const ushort n = tile.get_num_colors(at);
        bool layers = false;
        for (ushort j = 0; j < n; ++j) layers = layers || (tile.read(at, j, imageblock_data_rate::color).header.y & 0xffffu) != 0u;
        if (layers) {
            under = plainUnder(tile, at, shares, TileNodes{g->nodes_0}, &kernelContext);
        } else {
            for (ushort j = 0; j < n; ++j)
                under += plainSolidOf(tile.read(at, j, imageblock_data_rate::color).header, &kernelContext) * (n == 1 ? 1.0f : plainShare(shares, tile.get_color_coverage_mask(at, j)));
        }
    }
    const float3 v = all(ink == 0u) ? plainValue_0(p, under PLAIN_CONTEXT) : plainInkedValue_0(p, under, ink, g->flags_0 PLAIN_CONTEXT);
    TileSample made;
    made.header = uint4(as_type<uint3>(v), 0u), made.first = uint4(0u);
    tile.write(made, at, ushort(0xf));
}
