// The light round the lines that glow, as a frame whose shutter is looked up in few views shows it (engine.lines.drawn.glow, cpp's lines_tiles.cpp): from the grid
// that has all of it (lines_halo.h.slang) a pixel takes as much as what stands before the lines leaves to be seen, at eight moments, each solid thing as near as
// its own plane is where the light comes from: so a line on a floor or on a globe has its light whole on both sides. What is transparent before it dims it by
// quarters of the shutter, and CARDS: the cards that are read as pictures by halves.
import palladion.gpu.push;
#include "../tier1/half16.slang"
#include "lines.h.slang"
#include "lines_halo.h.slang"
#include "../regions/solids.h.slang"
#ifdef CARDS
#include "cards_before.slang"
#endif
struct Push {
    LinesHead* head;
    SolidAsked* asked;
    SolidPixel* solid;
    VeilPixel* veil;
    uint64_t cards;
    uint width, height, margin, pad;
    HALO_AT_FIELDS
    DescriptorHandle<RWTexture2D<float4>> to;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void csGlow(uint3 id : SV_DispatchThreadID) {
    const uint2 pixel = id.xy, size = uint2(g.width, g.height);
    if (any(pixel >= size)) return;
    const float2 x = float2(pixel) + 0.5;
    const HaloAt at = HALO_AT(g);
    float3 light = max(haloLight(at, x), 0.0);
    const uint2 tile = pixel / kSolidTile;
    const SolidAsked standing = g.asked[tile.y * ((g.width + kSolidTile - 1u) / kSolidTile) + tile.x];
    if (max(max(light.r, light.g), light.b) < 1e-5) light = float3(0.0);
    else {
        const float4 where = haloWhere(at, x);
        float left = 1.0;
        if (hasSolids(standing.word)) {
            const uint own = solidPlace(standing.word, pixel);
            if ((standing.word & ASKS_SOLID) != 0u) {
                const SolidPixel it = { loadAligned<16>((uint4*)(g.solid + own)), loadAligned<16>((uint4*)(g.solid + own) + 1) };
                const SolidMoments of = momentsOf(it, standing);
                left = 0.0;
                [ForceUnroll] for (uint m = 0; m < 8u; ++m)
                    left += 0.125 * haloSeen(where, of.near[m / 4u][m % 4u], float2(of.right[m / 4u][m % 4u], of.down[m / 4u][m % 4u]));
            }
            if ((standing.word & ASKS_VEIL) != 0u) {
                const uint4 of = loadAligned<16>((uint4*)(g.veil + own));
                float dims = 0.0;
                [ForceUnroll] for (uint q = 0; q < 4u; ++q) {
                    const float2 its = unpackHalf2(of[q]);
                    dims += 0.25 * lerp(its.y, 1.0, haloSeen(where, its.x));
                }
                left *= dims;
            }
        }
#ifdef CARDS
        if (left > 0.0 && where.x > 0.0) {
            const bool parallel_ = g.head->perspective == 0u;
            left *= 0.5 * (cardsLeave(g.head, g.margin, (Cards*)g.cards, pixel, 0.25, 1.0 / where.x, parallel_) + cardsLeave(g.head, g.margin, (Cards*)g.cards, pixel, 0.75, 1.0 / where.x, parallel_));
        }
#endif
        light *= left;
    }
    g.to[pixel] = float4(min(light, 65024.0), 0.0);
}
