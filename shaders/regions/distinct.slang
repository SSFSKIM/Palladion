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
