// The light round the lines that glow, as a frame whose shutter is looked up in few views shows it (engine.lines.drawn.glow, cpp's lines_tiles.cpp): from the grid
// that has all of it (lines_halo.h.slang) a pixel takes as much as what stands before the lines leaves to be seen, at eight moments, each solid thing as near as
// its own plane is where the light comes from: so a line on a floor or on a globe has its light whole on both sides. What is transparent before it dims it by
// quarters of the shutter, and CARDS: the cards that are read as pictures by halves. With it goes how far off its lines are, under 0 where most of it lies behind
// what is transparent there: whoever lays it knows by that what of the pixel lies before it (lined.slang).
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

// How near what is solid is at a pixel in the shutter's eighths; 0 where nothing is or nobody asked.
struct Nears { float4 of[2]; };
Nears nearsAt(int2 pixel) {
    Nears o;
    o.of[0] = o.of[1] = float4(0.0);
    if (any(pixel < 0) || any(pixel >= int2(g.width, g.height))) return o;
    const uint2 tile = uint2(pixel) / kSolidTile;
    const SolidAsked standing = g.asked[tile.y * ((g.width + kSolidTile - 1u) / kSolidTile) + tile.x];
    if (!hasSolids(standing.word) || (standing.word & ASKS_SOLID) == 0u) return o;
    const uint4 near = loadAligned<16>((uint4*)(g.solid + solidPlace(standing.word, uint2(pixel))));
    o.of[0] = nearOfCode(uint4(near.x & 0xffffu, near.x >> 16u, near.y & 0xffffu, near.y >> 16u), standing);
    o.of[1] = nearOfCode(uint4(near.z & 0xffffu, near.z >> 16u, near.w & 0xffffu, near.w >> 16u), standing);
    return o;
}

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
    float away = 0.0;
    if (max(max(light.r, light.g), light.b) < kLeastLight) light = float3(0.0);
    else {
        const float4 where = haloWhere(at, x);
        float left = 1.0, before = 0.0;
        if (hasSolids(standing.word)) {
            const uint own = solidPlace(standing.word, pixel);
            if ((standing.word & ASKS_SOLID) != 0u) {
                const SolidPixel it = { loadAligned<16>((uint4*)(g.solid + own)), loadAligned<16>((uint4*)(g.solid + own) + 1) };
                const SolidMoments of = momentsOf(it, standing);
                const float by = haloAside(at);
                const Nears right = nearsAt(int2(pixel) + int2(int(by), 0)), left_ = nearsAt(int2(pixel) - int2(int(by), 0)), down = nearsAt(int2(pixel) + int2(0, int(by))), up = nearsAt(int2(pixel) - int2(0, int(by)));
                left = 0.0;
                [ForceUnroll] for (uint m = 0; m < 8u; ++m) {
                    const uint q = m / 4u, e = m % 4u;
                    const float4 lean = haloLean(of.near[q][e], float4(right.of[q][e], left_.of[q][e], down.of[q][e], up.of[q][e]), by, float2(of.right[q][e], of.down[q][e]));
                    left += 0.125 * haloSeen(where, of.near[q][e], lean);
                }
            }
            if ((standing.word & ASKS_VEIL) != 0u) {
                const uint4 of = loadAligned<16>((uint4*)(g.veil + own));
                float dims = 0.0;
                [ForceUnroll] for (uint q = 0; q < 4u; ++q) {
                    const float2 its = unpackHalf2(of[q]);
                    const float seen = haloSeen(where, its.x);
                    dims += 0.25 * lerp(its.y, 1.0, seen), before += 0.25 * (1.0 - seen);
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
        away = clamp(1.0 / max(where.x, 1e-20), 1e-4, 65000.0) * (before > 0.5 ? -1.0 : 1.0);
    }
    g.to[pixel] = float4(min(light, 65024.0), away);
}
