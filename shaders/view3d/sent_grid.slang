// engine.sent_grid: fills the grid by which a frame's pixels read what surfaces send on (sent_light.slang), a group for 4 x 4 x 4 knots,
// which first says of any number of places which of them reach into it. The sums go by the places' order, so they are the same each time.
#include "sent_light.slang"
struct SentPlaces {  // sent_grid.cpp's
    float4 finer, first, knots;  // AroundLight's
};
struct SentPlace { float4 red, green, blue, less; };  // over the largest of them all
struct Push {
    SentPlaces* places;
    float4* at;          // of each, from the middle; w: 1 over the square of how far it counts
    SentPlace* light;    // and what it says
    uint count, before;  // how many; and of them for all but the other sides of thin sheets, whose grid is below: the groups past the first one's
    uint below, pad;     // the first group's place in z
    DescriptorHandle<RWTexture2D<float4>> grid;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float3 knotAt(float3 knot) { return sinh(knot / g.places->knots.xyz + g.places->first.xyz) / g.places->finer.xyz; }

static const uint kSide = 4u, kWords = 32u, kAtOnce = 32u * kWords;
groupshared uint sNear[kWords];
[shader("compute")]
[numthreads(kSide, kSide, kSide)]
void csSentGrid(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex) {
    const uint layer = group.z + g.below, layers = kSentKnots / kSide, beyond = layer / layers;
    const uint3 first = kSide * uint3(group.xy, layer % layers), knot = first + local;
    const float3 at = knotAt(float3(knot)), lo = knotAt(float3(first)), hi = knotAt(float3(first + kSide - 1u));
    const uint begin = beyond != 0u ? g.before : 0u, count = beyond != 0u ? g.count : g.before, threads = kSide * kSide * kSide;
    float all = 0.0;
    SentSums o = (SentSums)0;
    [loop] for (uint from = begin; from < count; from += kAtOnce) {
        if (index < kWords) sNear[index] = 0u;
        GroupMemoryBarrierWithGroupSync();
        [loop] for (uint k = from + index; k < min(from + kAtOnce, count); k += threads) {
            const float4 p = g.at[k];
            const float3 d = p.xyz - clamp(p.xyz, lo, hi);
            if (dot(d, d) * p.w < 1.001) InterlockedOr(sNear[(k - from) >> 5], 1u << ((k - from) & 31u));
        }
        GroupMemoryBarrierWithGroupSync();
        [loop] for (uint word = 0u; word < kWords; ++word)
            [loop] for (uint bits = sNear[word]; bits != 0u; bits &= bits - 1u) {
                const uint k = from + 32u * word + firstbitlow(bits);
                const float4 p = g.at[k];
                const float3 d = p.xyz - at;
                const float t = 1.0 - dot(d, d) * p.w;
                if (t <= 0.0) continue;
                const float w = p.w * t * t * t;
                const SentPlace f = g.light[k];
                all += w, o.red += w * f.red, o.green += w * f.green, o.blue += w * f.blue, o.lacks += w * f.less.rgb;
            }
        GroupMemoryBarrierWithGroupSync();
    }
    if (all == 0.0)  // beyond them all, where no camera looked when they were made
        [loop] for (uint k = begin; k < count; ++k) {
            const float4 p = g.at[k];
            const float3 d = p.xyz - at;
            const float t = 1.0 / (1.0 + dot(d, d) * p.w), w = p.w * t * t * t * t;
            const SentPlace f = g.light[k];
            all += w, o.red += w * f.red, o.green += w * f.green, o.blue += w * f.blue, o.lacks += w * f.less.rgb;
        }
    const float one = 1.0 / all;
    const uint2 p = kSentKnots * uint2(knot.z % kSentAcross, knot.z / kSentAcross) + knot.xy + uint2(0u, kSentSide * beyond);
    g.grid[p] = o.red * one;
    g.grid[p + uint2(kSentTile, 0u)] = o.green * one;
    g.grid[p + uint2(0u, kSentTile)] = o.blue * one;
    g.grid[p + kSentTile] = float4(o.lacks * one, 0.0);
}
