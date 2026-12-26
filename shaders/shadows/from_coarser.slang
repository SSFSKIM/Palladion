//! targets spirv
// What a node of the lamps' shares takes for a view of the same at half its size, by joins.slang's words: each surface the
// light between the pixels that answer for it, and the list of those that ask for themselves (shared_rays.slang's csOwn).
// Where a lamp's shares there differ by more than `spread` its edge is too narrow for them; where none answers nobody knows.
#include "trace.slang"
#include "arrives.slang"

static const uint kCountAt = 12u, kLitAt = 15u, kBesideAt = 16u;  // joins.slang's

struct TakePush {
    ShadowFrame* frame;
    uint* own;           // shared_rays.slang's
    uint* turn;          // kTileHead words: of its `tiles` what csOwn takes, kTurn
    uint* rest;
    uint* wasRest;
    uint* joinsRest;
    uint4* others;
    DescriptorHandle<RWTexture2D<uint>> light;
    DescriptorHandle<Texture2D<uint>> wasLight;
    DescriptorHandle<Texture2D<uint>> wasMore;
    DescriptorHandle<Texture2D<uint>> joins;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<uint2>> s;
    uint wasRoom;
    float spread;
    uint2* answersRest;  // view3d/coarse_light.slang's, or 0: those that have their light already ask for none
    DescriptorHandle<Texture2D<float4>> answers;
};
[[vk::push_constant]] ConstantBuffer<TakePush> gTake;

groupshared uint groupRest;

bool answered(int2 p, uint index) {
    if (uint64_t(gTake.answersRest) == 0u) return false;
    if (index == kFirstSurface) return gTake.answers.Load(int3(p, 0)).w >= 0.0;
    return (gTake.answersRest[index].y >> 31) == 0u;
}
uint takenOf(uint word, int2 p, out uint asks) {
    asks = 0u;
    if ((word >> kLitAt & 1u) == 0u) return ~0u;
    const int2 corner = (p - 1) >> 1;
    uint3 low = 1023u, high = 0u, sum = 0u;
    uint weight = 0u;
    bool narrow = false;
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        const uint which = word >> 3u * k & 7u;
        if (which == 0u) continue;
        const int2 q = corner + int2(k & 1u, k >> 1);
        uint v;
        if (which == 1u) v = gTake.wasLight.Load(int3(q, 0));
        else {
            const uint at = gTake.wasMore.Load(int3(q, 0)) + which - 2u;
            v = at < gTake.wasRoom ? gTake.wasRest[at] : ~0u;
        }
        narrow = narrow || narrowIn(v);
        const uint3 one = uint3(v & 1023u, v >> 10 & 1023u, v >> 20 & 1023u);
        // The pixel's middle lies a quarter of the way between two of theirs.
        const uint w = ((k & 1u) != (uint(p.x) & 1u) ? 3u : 1u) * ((k >> 1) != (uint(p.y) & 1u) ? 3u : 1u);
        low = min(low, one), high = max(high, one), sum += one * w, weight += w;
    }
    if (weight == 0u || narrow || (word >> kBesideAt & 1u) != 0u) asks = 7u;
    if (weight == 0u) return ~0u;
    const uint3 u = (sum + weight / 2u) / weight;
    const bool3 apart = float3(high - low) > gTake.spread * 1023.0;
    asks |= (apart.x ? 1u : 0u) | (apart.y ? 2u : 0u) | (apart.z ? 4u : 0u);
    return u.x | u.y << 10 | u.z << 20;
}
void listOwn(int2 p, uint k, uint asks, uint triangle) {
    ShadowFrame* f = gTake.frame;
    asks &= lightsOf(f, triangle);
    if (asks == 0u) return;
    uint o;
    InterlockedAdd(gTake.own[kOwnCount], 1u, o);
    if (o >= f->list) return;
    if (opensGroup(o)) InterlockedAdd(gTake.own[0], 1u);
    gTake.own[kOwnHead + 2u * o] = uint(p.x) | uint(p.y) << 16;
    gTake.own[kOwnHead + 2u * o + 1u] = k | asks << 2 | 3u << 5;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csTake(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    ShadowFrame* f = gTake.frame;
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) {
        gTake.own[1] = gTake.own[2] = 1u, gTake.turn[kTurn] = 0u, gTake.turn[kTurn + 1u] = 0u;
        gTake.own[kOwnGiven] = f->list, gTake.own[kOwnGiven + 1u] = f->room;
    }
    if (all(id.xy < uint2(f->camera.width, f->camera.height))) {
        const int2 p = int2(id.xy);
        const uint word = gTake.joins.Load(int3(p, 0)), count = word >> kCountAt & 7u;
        uint asks = 0u;
        gTake.light.Store(p, answered(p, kFirstSurface) ? ~0u : takenOf(word, p, asks));
        if (asks != 0u) listOwn(p, 0u, asks, gTake.s.Load(int3(p, 0)).y);
        if (count > 1u) {
            const uint more = gTake.more.Load(int3(p, 0));
            InterlockedMax(groupRest, more + count - 1u);
            for (uint k = 1; k < count; ++k) {
                const uint index = more + k - 1u;
                if (index >= f->room) break;
                asks = 0u;
                gTake.rest[index] = answered(p, index) ? ~0u : takenOf(gTake.joinsRest[index], p, asks);
                if (asks != 0u) listOwn(p, k, asks, gTake.others[index].w);
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(gTake.own[kOwnRest], groupRest);
}
