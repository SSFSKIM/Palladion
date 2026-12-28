// The distinct motions of those that a group's threads hold (shutter.slang; view3d/motion.slang makes a tile's own).
#pragma once
#include "../tier1/half16.slang"

static const uint kMost = 8u;
static const uint kChanging = 1u << 30u;  // a changing surface in this tile
struct List {
    uint n;  // count in the low byte; bit 30: kChanging; bit 31: some pixel of the transparent layer itself
    float longest;
    uint v[kMost];
};
// A motion's code. A surface that stands still has kRests, zero with its signs set, and the empty background 0: the same
// motion, and where both are there the surface's is listed.
static const uint kRests = 0x80008000u;
float2 resting(float2 v) { return all(v == 0.0) ? asfloat(uint2(0x80000000u)) : v; }
uint packed(float2 v) { return packHalf2(v.x, v.y); }
float2 unpacked(uint v) { return unpackHalf2(v); }
// How far two motions are from each other, in px. What stands still, whose motion is zero exactly, and what creeps past it
// are kept apart sooner than two that move: one's edge is seen to blur against the other's sharp light.
float between(float2 a, float2 b) { return distance(a, b) * (all(a == 0.0) != all(b == 0.0) ? 8.0 : 1.0); }

// Which of a list's motions go together, four bits for each: the first of its group. Those of a group lead from one to the next by steps of no more than
// `limit`: one surface's that bends, turns or comes nearer, whose neighbouring places have neighbouring motions, or things that part by less than an
// eye would miss. 0: all go together.
uint together(uint v[kMost], uint n, float limit) {
    uint first[kMost];
    for (uint j = 0; j < n; ++j) {
        first[j] = j;
        for (uint k = 0; k < j; ++k) {
            const uint a = min(first[j], first[k]), b = max(first[j], first[k]);
            if (a == b || distance(unpacked(v[j]), unpacked(v[k])) > limit) continue;
            for (uint i = 0; i <= j; ++i) if (first[i] == b) first[i] = a;
        }
    }
    uint all_ = 0u;
    for (uint j = 0; j < n; ++j) all_ |= first[j] << (4u * j);
    return all_;
}
uint groupOf(uint groups, uint m) { return groups >> (4u * m) & 15u; }

// The longest, then each time the one farthest from those taken; of equal ones the largest code, so the order in which
// they arrived does not matter.
groupshared uint sharedMotion[256];
groupshared float sharedApart[256];
groupshared uint sharedBest, sharedTie, sharedFlags;

void pick(uint i, bool ours, float value) {
    GroupMemoryBarrierWithGroupSync();  // every thread has read the last answer
    if (i == 0u) { sharedBest = 0u; sharedTie = 0u; }
    GroupMemoryBarrierWithGroupSync();
    if (ours) InterlockedMax(sharedBest, asuint(value));
    GroupMemoryBarrierWithGroupSync();
    if (ours && asuint(value) == sharedBest) InterlockedMax(sharedTie, sharedMotion[i]);
    GroupMemoryBarrierWithGroupSync();
}
void distinct(uint i, bool ours, uint most, float tolerance, List* to) {
    const float2 v = unpacked(sharedMotion[i]);
    pick(i, ours, length(v));
    float apart = 1e30;
    uint n = 0;
    const float longest = asfloat(sharedBest);
    for (; n < most;) {
        const uint taken = sharedTie;
        if (i == 0u) to->v[n] = taken;
        ++n;
        apart = min(apart, between(v, unpacked(taken)));
        pick(i, ours, apart);
        if (asfloat(sharedBest) <= tolerance) break;
    }
    if (i == 0u) { to->longest = longest; to->n = n | sharedFlags; }
}
