// The distinct motions of those that a group's threads hold (shutter.slang; view3d/motion.slang makes a tile's own).
#pragma once
#include "../tier1/half16.slang"

static const uint kMost = 8u;
struct List {
    uint n;  // bit 31: some pixel of the transparent layer itself; bit 30: something narrow (narrow())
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
groupshared uint sharedBest, sharedTie, sharedGlass, sharedNarrow;

void pick(uint i, bool ours, float value) {
    GroupMemoryBarrierWithGroupSync();  // every thread has read the last answer
    if (i == 0u) { sharedBest = 0u; sharedTie = 0u; }
    GroupMemoryBarrierWithGroupSync();
    if (ours) InterlockedMax(sharedBest, asuint(value));
    GroupMemoryBarrierWithGroupSync();
    if (ours && asuint(value) == sharedBest) InterlockedMax(sharedTie, sharedMotion[i]);
    GroupMemoryBarrierWithGroupSync();
}
// Whether the pixel is in a row or a column of a few that move together, with others at both ends that go elsewhere: part of
// a wire, a blade or a small thing, or of a gap between two. A lookup at moments that lie `most` px apart passes over some of
// those altogether, one that is wider is seen at one of them at least. What goes on past the tile's border is taken for one
// where the tile has no more than a pixel of it, two rows or columns on as well: a slanting edge has that at its corner.
bool narrow(uint i, float most, float tolerance) {
    const float2 v = unpacked(sharedMotion[i]);
    const int far = int(most) + 1;
    for (uint axis = 0; axis < 2u; ++axis) {
        const int at = int(axis == 0u ? i & 15u : i >> 4u), stride = axis == 0u ? 1 : 16, row = int(axis == 0u ? i >> 4u : i & 15u);
        int ends = 0, wide = -1;
        bool past = false;
        for (int side = -1; side <= 1; side += 2) {
            int k = 1;
            while (k <= far && at + side * k >= 0 && at + side * k < 16 && distance(v, unpacked(sharedMotion[int(i) + side * k * stride])) <= tolerance) ++k;
            if (k > far) continue;
            ++ends, wide += k;
            past = past || at + side * k < 0 || at + side * k >= 16;
        }
        if (ends != 2 || float(wide) > (past ? 1.0 : most)) continue;
        bool goesOn = true;
        for (int side = -2; past && side <= 2; side += 4)
            if (row + side >= 0 && row + side < 16) {
                const int on = int(i) + side * (17 - stride);
                goesOn = goesOn && distance(v, unpacked(sharedMotion[on])) <= tolerance && distance(v, unpacked(sharedMotion[on + (at == 0 ? stride : -stride)])) > tolerance;
            }
        if (goesOn) return true;
    }
    return false;
}
void distinct(uint i, bool ours, uint most, float tolerance, List* to) {
    const float2 v = unpacked(sharedMotion[i]);
    if (i == 0u) sharedNarrow = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (ours && narrow(i, 1.25 * tolerance /* Params::apart */, tolerance)) InterlockedOr(sharedNarrow, 1u);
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
    if (i == 0u) { to->longest = longest; to->n = n | sharedGlass << 31u | sharedNarrow << 30u; }
}
