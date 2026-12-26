// A view's light as engine.light_kept says it (cpp/render/kept/kept.h), made from the whole of it, for the tests: of the pixels
// that `every` chooses nothing is told, and they are to be asked for.
import palladion.gpu.push;
#include "../view3d/surfaces.slang"
#include "parts.slang"
#include "../kept/product.slang"
struct Push {
    uint width, height;
    uint every, side;  // one in so many squares of so many pixels, scattered; 0: none
    uint* asked;       // the product's: the section of this light,
    uint4* knots;
    uint4* round;
    uint4* rest;
    uint4* from;       // and the light that it is made from
    uint4* fromRest;
    uint others, pad;  // records of the last that there is room for in both
    Texture2D<float4>.Handle light, openA, openB;
    Texture2D<uint2>.Handle k;
    Texture2D<uint>.Handle more;
};
[[vk::push_constant]]
Push g;
uint2 size() { return uint2(g.width, g.height); }
bool isAsked(uint2 p) {
    if (g.every == 0u) return false;
    const uint2 b = p / g.side;
    uint h = b.x * 0x9e3779b1u ^ b.y * 0x85ebca77u;
    h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 13;
    return h % g.every == 0u;
}
static const float4 kWaits = float4(-1, 0, 0, 0);
Knots whole() { Knots o = { g.from, size() }; return o; }

[shader("compute")]
[numthreads(64, 1, 1)]
void csOthers(uint3 id : SV_DispatchThreadID) {
    if (id.x < g.others) g.rest[id.x] = g.fromRest[id.x];
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csKnots(uint3 id : SV_DispatchThreadID) {
    const uint2 n = whole().count();
    if (any(id.xy >= n)) return;
    g.knots[whole().first() + id.y * n.x + id.x] = isAsked(id.xy * kKnotsApart) ? uint4(0u) : whole().knot(id.xy);
}
groupshared uint groupApart[2], groupAsked[2];
[shader("compute")]
[numthreads(8, 8, 1)]
void csPixels(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    if (at < 2u) groupApart[at] = groupAsked[at] = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint bit = lane.x | (lane.y & 3u) << 3;
    if (all(id.xy < size())) {
        const uint count = g.k.Load(int3(id.xy, 0)).y >> 28;
        const bool asked = count != 0u && isAsked(id.xy), was = whole().apart(int2(id.xy));
        bool leans = false;  // on a knot that nothing is told of
        if (!was) {
            const uint2 low = id.xy / kKnotsApart, on = id.xy - low * kKnotsApart;
            for (uint c = 0; c < 4; ++c) {
                const uint2 to = uint2(c & 1u, c >> 1);
                if (!any(to != 0u && on == 0u)) leans = leans || isAsked(min(low + to, whole().count() - 1u) * kKnotsApart);
            }
        }
        if (was || asked || leans) {
            InterlockedOr(groupApart[lane.y >> 2], 1u << bit);
            float4 part = g.light.Load(int3(id.xy, 0));
            Opens opens = { g.openA.Load(int3(id.xy, 0)), g.openB.Load(int3(id.xy, 0)) };
            if (!was) whole().between(int2(id.xy), part, opens);
            g.round[id.y * g.width + id.x] = asked && part.w >= 0.0 ? uint4(packAround(kWaits), 0u, 0u) : uint4(packAround(part), packOpens(opens));
        }
        if (asked) {
            InterlockedOr(groupAsked[lane.y >> 2], 1u << bit);
            for (uint k = 1; k < count; ++k) {
                const uint other = g.more.Load(int3(id.xy, 0)) + k - 1u;
                if (other < g.others && aroundOf(g.rest[other].xy).w >= 0.0) g.rest[other] = uint4(packAround(kWaits), 0u, 0u);
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at != 0u) return;
    ((uint2*)g.knots)[group.y * whole().tiles().x + group.x] = uint2(groupApart[0], groupApart[1]);
    const Asked to = { g.asked, size(), kBitsOfRound };
    g.asked[to.wordOf(group.xy)] = groupAsked[0], g.asked[to.wordOf(group.xy) + 1u] = groupAsked[1];
    if (all(group.xy == 0u)) g.asked[1] = g.asked[2] = g.asked[kAskedOne + 1u] = g.asked[kAskedOne + 2u] = 1u;
    if ((groupAsked[0] | groupAsked[1]) == 0u) return;
    uint n;
    InterlockedAdd(g.asked[kAskedCount], 1u, n);
    InterlockedAdd(g.asked[kAskedOne], 1u);
    InterlockedMax(g.asked[0], n / 64u + 1u);
    g.asked[to.list() + n] = group.x | group.y << 16;
}
