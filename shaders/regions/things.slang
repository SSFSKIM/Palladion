// The things that a tile shows or that come to it within the shutter, for one view in the middle (view3d/poses.slang):
// distinct.slang's list of motions, by whose motion it is. Two entries are of one thing only where its depths lead to places
// of the view that lie apart, as with a floor that runs away from a camera that moves.
#pragma once
#include "distinct.slang"
#include "../view3d/poses.slang"

struct Things {
    uint n;         // how many; bit 8 + m: entry m doesn't go straight; bit 31: some pixel of the transparent layer itself
    float longest;  // the longest way, px over the whole shutter
    uint v[kMost];      // its motion from the opening to the close, packed
    uint set[kMost];
    float z[kMost];     // a depth that the view has it in; of what bends the bits of its way from the opening to here, packed
    float near[kMost];  // in a tile's own list the nearest that it has there; in a shutter's the nearest it comes in the tile
    float way[kMost];   // how far it goes
};
static const uint kCurved = 1u << 8u;

// The moments at which two depths of a thing are held against each other: the ends, and of what turns two more, for after a
// whole turn the ends are one.
uint momentsOf(uint set) { return goesStraight(set) ? 2u : 4u; }
float momentOf(uint set, uint e) { return goesStraight(set) ? float(e) : e < 2u ? 0.25 * float(e) : 0.25 * float(e + 1u); }
// How far a thing goes over the shutter from a place of the view.
float wayOf(PoseRows* rows, uint set, float2 at, float z) {
    float sum = 0.0;
    const uint n = posesIn(set);
    float2 last = goes(rows[set & 0xffffffu], at, z).xy;
    for (uint k = 1; k < n; ++k) {
        const float2 next = goes(rows[(set & 0xffffffu) + k], at, z).xy;
        sum += distance(last, next);
        last = next;
    }
    return sum;
}

#ifdef LISTS_THINGS
// A tile's own, by the 256 threads of a group, each with a pixel: its motion in sharedMotion, its thing and depth here. What is
// taken: the longest motion's, then each time what is farthest from those taken; of equals the last pixel, so nothing depends
// on timing. `middle`: the tile's.
groupshared uint sharedSet[256];
groupshared float sharedDepth[256];
groupshared float2 sharedLead[4];
groupshared uint sharedNear[kMost], sharedCurved, sharedLongest;
void pickThread(uint i, bool ours, float value) {
    GroupMemoryBarrierWithGroupSync();
    if (i == 0u) { sharedBest = 0u; sharedTie = 0u; }
    GroupMemoryBarrierWithGroupSync();
    if (ours) InterlockedMax(sharedBest, asuint(value));
    GroupMemoryBarrierWithGroupSync();
    if (ours && asuint(value) == sharedBest) InterlockedMax(sharedTie, i + 1u);
    GroupMemoryBarrierWithGroupSync();
}
void listThings(uint i, bool ours, bool curved, float2 middle, Posed* posed, Things* to) {
    PoseRows* rows = rowsOf(posed);
    const uint set = sharedSet[i];
    const float z = sharedDepth[i];
    const float2 v = unpacked(sharedMotion[i]);
    // Where this pixel's depth leads from the tile's middle, at the moments asked.
    const uint asked = ours && posesIn(set) > 1u && !bends(set) ? momentsOf(set) : 0u;
    float2 lead[4];
    for (uint e = 0; e < 4u; ++e) {
        lead[e] = float2(0.0);
        if (e < asked) lead[e] = comes(poseAt(rows, set, momentOf(set, e)), middle, z);
    }
    if (i == 0u) { sharedCurved = 0u; sharedLongest = 0u; }
    if (i < kMost) sharedNear[i] = 0u;
    pickThread(i, ours, length(v));
    float apart = 1e30;
    uint n = 0u, mine = 0u;
    while (n < kMost && sharedTie != 0u) {
        const uint taken = sharedTie - 1u;
        if (i == taken) {
            for (uint e = 0; e < 4u; ++e) sharedLead[e] = lead[e];
            const float way = asked != 0u ? wayOf(rows, set, middle, z) : length(v);
            to->v[n] = sharedMotion[i];
            to->set[n] = set;
            to->z[n] = z;
            to->way[n] = way;
            InterlockedMax(sharedLongest, asuint(way));
        }
        GroupMemoryBarrierWithGroupSync();
        float d = 1e6;
        if (sharedSet[taken] == set) {
            d = 0.0;
            if (bends(set)) d = between(v, unpacked(sharedMotion[taken]));
            else for (uint e = 0; e < asked; ++e) { const float2 off = abs(lead[e] - sharedLead[e]); d = max(d, max(off.x, off.y)); }
        }
        if (d < apart) { apart = d; mine = n; }
        ++n;
        pickThread(i, ours, apart);
        if (asfloat(sharedBest) <= posed->tolerance) break;
    }
    if (ours && !bends(set)) InterlockedMax(sharedNear[mine], asuint(max(z, 0.0)));
    if (ours && bends(set)) InterlockedMax(sharedNear[mine], asuint(1.0));  // what bends may come nearer than here
    if (ours && curved) InterlockedOr(sharedCurved, kCurved << mine);
    GroupMemoryBarrierWithGroupSync();
    if (i < n) to->near[i] = asfloat(sharedNear[i]);
    if (i == 0u) { to->longest = asfloat(sharedLongest); to->n = n | sharedCurved | sharedGlass << 31u; }
}
#endif
