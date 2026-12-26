//! targets spirv
// What a node of the lamps' shares takes for a view of the same at half its size, by joins.slang's words: each surface the
// light between the pixels that answer for it, and the list of those that ask for themselves (shared_rays.slang's csOwn).
// Where a lamp's shares there differ by more than `spread` its edge is too narrow for them, unless the sixteen about it say that
// they lie on a line (kMostBend); where none answers nobody knows.
#include "trace.slang"

static const uint kCountAt = 12u, kLitAt = 15u, kBesideAt = 16u, kAroundAt = 17u;  // joins.slang's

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
};
[[vk::push_constant]] ConstantBuffer<TakePush> gTake;

groupshared uint groupRest;
// The first surfaces' light at 8 by 8 places, as joins.slang has them about a tile.
static const int kRing = 8;
groupshared uint groupLight[kRing * kRing];
float3 shareAt(int2 r) {
    const uint v = groupLight[clamp(r.y, 0, kRing - 1) * kRing + clamp(r.x, 0, kRing - 1)];
    return float3(v & 1023u, v >> 10 & 1023u, v >> 20 & 1023u) * (1.0 / 1023.0);
}
// How far the light at the two places between lies from the lines through their neighbours, the most of the four lines that the
// four places are on. What is read between them is off by a tenth of that.
static const float kMostBend = .1, kMostSlope = .4;
float3 bendAbout(int2 r) {
    float3 o = 0.0;
    [ForceUnroll] for (int k = 0; k < 2; ++k)
        [ForceUnroll] for (int axis = 0; axis < 2; ++axis) {
            const int2 way = axis == 0 ? int2(1, 0) : int2(0, 1), at = r + (axis == 0 ? int2(0, k) : int2(k, 0));
            const float3 a = shareAt(at - way), b = shareAt(at), c = shareAt(at + way), d = shareAt(at + 2 * way);
            o = max(o, max(abs(a - 2.0 * b + c), abs(b - 2.0 * c + d)));
        }
    return o;
}

uint takenOf(uint word, int2 p, int2 ring, out uint asks) {
    asks = 0u;
    if ((word >> kLitAt & 1u) == 0u) return ~0u;
    const int2 corner = (p - 1) >> 1;
    uint3 low = 1023u, high = 0u, sum = 0u;
    uint weight = 0u;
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
        const uint3 one = uint3(v & 1023u, v >> 10 & 1023u, v >> 20 & 1023u);
        // The pixel's middle lies a quarter of the way between two of theirs.
        const uint w = ((k & 1u) != (uint(p.x) & 1u) ? 3u : 1u) * ((k >> 1) != (uint(p.y) & 1u) ? 3u : 1u);
        low = min(low, one), high = max(high, one), sum += one * w, weight += w;
    }
    if (weight == 0u || (word >> kBesideAt & 1u) != 0u) asks = 7u;
    if (weight == 0u) return ~0u;
    const uint3 u = (sum + weight / 2u) / weight;
    bool3 apart = float3(high - low) > gTake.spread * 1023.0;
    if (any(apart) && (word >> kAroundAt & 1u) != 0u)
        apart = apart && (float3(high - low) > kMostSlope * 1023.0 || bendAbout(corner - ring) > kMostBend);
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
void csTake(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    ShadowFrame* f = gTake.frame;
    if (at == 0u) groupRest = 0u;
    const int2 ring = int2(group.xy) * 4 - 2;
    const int2 q = clamp(ring + int2(at % uint(kRing), at / uint(kRing)), 0, int2(int(f->camera.width + 1u) / 2, int(f->camera.height + 1u) / 2) - 1);
    groupLight[at] = gTake.wasLight.Load(int3(q, 0));
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) {
        gTake.own[1] = gTake.own[2] = 1u, gTake.turn[kTurn] = 0u, gTake.turn[kTurn + 1u] = 0u;
        gTake.own[kOwnGiven] = f->list, gTake.own[kOwnGiven + 1u] = f->room;
    }
    if (all(id.xy < uint2(f->camera.width, f->camera.height))) {
        const int2 p = int2(id.xy);
        const uint word = gTake.joins.Load(int3(p, 0)), count = word >> kCountAt & 7u;
        uint asks;
        gTake.light.Store(p, takenOf(word, p, ring, asks));
        if (asks != 0u) listOwn(p, 0u, asks, gTake.s.Load(int3(p, 0)).y);
        if (count > 1u) {
            const uint more = gTake.more.Load(int3(p, 0));
            InterlockedMax(groupRest, more + count - 1u);
            for (uint k = 1; k < count; ++k) {
                const uint index = more + k - 1u;
                if (index >= f->room) break;
                gTake.rest[index] = takenOf(gTake.joinsRest[index], p, ring, asks);
                if (asks != 0u) listOwn(p, k, asks, gTake.others[index].w);
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(gTake.own[kOwnRest], groupRest);
}
