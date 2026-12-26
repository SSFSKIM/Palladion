//! targets spirv
// A view's surfaces at half its size each way (cpp/render/shadows): a product like engine.surfaces', of which passes that
// ask for light can be asked in place of the view itself. Of the four samples of a pixel here each is one of the view's
// four pixels there: the surface that this one has at the sample's place. So what passes ask of it is what they would
// have asked of a view drawn at half the size.
#include "../view3d/surfaces.slang"

struct Coarser {
    SurfaceCamera camera;  // of this product
    uint room;             // records of `rest`
    uint pad0, pad1, pad2;
};                         // then view3d::chunk_draws
struct CoarserPush {
    Coarser* frame;
    uint4* fineRest;
    uint4* rest;
    uint* head;            // how many records were asked for; and the room
    DescriptorHandle<Texture2D<uint2>> fineK;
    DescriptorHandle<Texture2D<uint2>> fineS;
    DescriptorHandle<Texture2D<uint>> fineMore;
    DescriptorHandle<RWTexture2D<uint2>> k;
    DescriptorHandle<RWTexture2D<uint2>> s;
    DescriptorHandle<RWTexture2D<uint>> more;
    uint fineWidth, fineHeight;
};
[[vk::push_constant]] ConstantBuffer<CoarserPush> gCoarser;

// Of a pixel's sample k: which of the four pixels it lies in, and that one's sample next to it.
static const uint kInPixel[4] = { 0u, 1u, 2u, 3u }, kNextTo[4] = { 1u, 3u, 0u, 2u };

[shader("compute")]
[numthreads(8, 8, 1)]
void csCoarser(uint3 id : SV_DispatchThreadID) {
    Coarser* f = gCoarser.frame;
    if (all(id.xy == 0u)) gCoarser.head[1] = f->room;
    const SurfaceCamera c = f->camera;
    if (any(id.xy >= uint2(c.width, c.height))) return;
    uint* chunks = (uint*)(f + 1);
    const Surfaces fine = { gCoarser.fineRest, gCoarser.fineK, gCoarser.fineS, gCoarser.fineMore };
    const float side = c.pixel;
    Surface of[4];
    float3 at[4];
    uint samples[4], who[4], many = 0u;
    for (uint k = 0; k < 4; ++k) samples[k] = 0u, who[k] = 0u;
    for (uint k = 0; k < 4; ++k) {
        const int2 q = int2(id.xy) * 2 + int2(kInPixel[k] & 1u, kInPixel[k] >> 1);
        if (any(q >= int2(gCoarser.fineWidth, gCoarser.fineHeight))) continue;
        const uint count = surfaceCount(fine, q);
        for (uint j = 0; j < count; ++j) {
            const Surface s = surfaceAt(fine, q, j);
            if ((s.samples >> kNextTo[k] & 1u) == 0u) continue;
            // The point of its plane there, by this product's camera: the view's has the same lines at twice the pixel.
            const float2 px = (float2(q) + s.place) * .5;
            const float3 there = c.origin + sight(c, px) * s.depth + (c.perspective == 0.0 ? c.across * px.x + c.down * px.y : 0.0);
            const uint draw = thingIn(chunks, s.triangle);
            uint g = 0u;
            for (; g < many; ++g)
                if (who[g] == draw && of[g].lit == s.lit && dot(of[g].flat, s.flat) > .9 && dot(of[g].normal, s.normal) > .9 &&
                    abs(dot(there - at[g], of[g].flat)) < 1.5 * side * (c.perspective != 0.0 ? s.depth : 1.0)) break;
            if (g == many) of[g] = s, at[g] = there, who[g] = draw, ++many;
            samples[g] |= 1u << k;
            break;
        }
    }
    uint more = 0u;
    if (many > 1u) {
        InterlockedAdd(gCoarser.head[0], many - 1u, more);
        if (more + many - 1u > f->room) many = 1u, more = 0u;  // the frame is made again
    }
    gCoarser.more.Store(int2(id.xy), more);
    if (many == 0u) {
        gCoarser.k.Store(int2(id.xy), 0u), gCoarser.s.Store(int2(id.xy), 0u);
        return;
    }
    for (uint g = 0; g < many; ++g) {
        float2 place = 0.0;
        for (uint k = 0; k < 4; ++k) if ((samples[g] >> k & 1u) != 0u) place += kSurfaceSamples[k];
        const float2 px = float2(id.xy) + place / float(countbits(samples[g]));
        const float3 way = sight(c, px), from = c.origin + (c.perspective == 0.0 ? c.across * px.x + c.down * px.y : 0.0);
        // Its depth at the place that this product's reader takes it to be at.
        const float into = dot(way, of[g].flat);
        float depth = of[g].depth;
        if (abs(into) > 1e-4 * length(way)) {
            const float d = dot(at[g] - from, of[g].flat) / into;
            if (abs(d - depth) < .05 * depth) depth = d;
        }
        const uint2 key = packK(depth, of[g].flat, many), word = packS(of[g].normal, samples[g], 0u, of[g].lit, of[g].back, of[g].triangle);
        if (g == 0u) gCoarser.k.Store(int2(id.xy), key), gCoarser.s.Store(int2(id.xy), word);
        else gCoarser.rest[more + g - 1u] = uint4(key, word);
    }
}
