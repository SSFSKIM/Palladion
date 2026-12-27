// The things that a tile shows or that come to it within the shutter, for one view in the middle (view3d/poses.slang):
// distinct.slang's list of motions, by whose motion it is. Two entries are of one thing only where its depths lead to places
// of the view that lie apart, as with a floor that runs away from a camera that moves.
#pragma once
#include "distinct.slang"
#include "../view3d/poses.slang"

struct Things {
    uint n;         // how many; bit 8 + m: entry m doesn't go straight; bit 30: there are others, which go about as one that
                    // is listed does (kMore); bit 31: some pixel of the transparent layer itself
    float longest;  // the longest way, px over the whole shutter
    uint v[kMost];      // its motion from the opening to the close, packed
    uint set[kMost];
    float z[kMost];     // a depth that the view has it in; of what bends the bits of its way from the opening to here, packed
    float near[kMost];  // in a tile's own list the nearest that it has there; in a shutter's the nearest it comes in the tile
    float way[kMost];   // how far it goes
};
static const uint kCurved = 1u << 8u, kMore = 1u << 30u;
// What a square of 4 pixels of a view shows, for a way that goes through it: its thing and about its depth, or kMixed, where it shows more than
// that. Sixteen a tile, row after row, after all tiles' own lists (Things) of a view.
struct Block { uint set; float z; };
static const uint kMixed = ~0u, kBlocks = 16u;

// Which places of the view are at `at` at four moments, a thing in the depth z: the ends, and two between, for after a whole turn
// the ends are one. `from` and `over`: of what bends its way from the opening to here, and from there to the close.
struct Leads { float2 at[4]; };
Leads leadsOf(PoseRows* rows, uint set, float z, float2 from, float2 over, float2 at) {
    Leads to;
    to.at[0] = at;
    to.at[1] = at;
    const bool turns = !goesStraight(set);
    if (bends(set)) {
        to.at[0] = at - from;
        to.at[1] = at - (from + over);
        to.at[2] = at - onWay(from, from + over, -0.5);
        to.at[3] = at - onWay(from, from + over, 0.5);
        return to;
    }
    if (posesIn(set) > 1u) {
        to.at[0] = comes(poseAt(rows, set, 0.0), at, z);
        to.at[1] = comes(poseAt(rows, set, 1.0), at, z);
        if (turns) {
            to.at[2] = comes(poseAt(rows, set, 0.25), at, z);
            to.at[3] = comes(poseAt(rows, set, 0.75), at, z);
        }
    }
    if (!turns) {
        to.at[2] = 0.5 * (to.at[0] + at);
        to.at[3] = 0.5 * (to.at[1] + at);
    }
    return to;
}
// How unlike two are, px: how far apart they lead. Two things are never alike, but where there are too many for a list it leaves
// out those that go as another does (`alike`: px that count as none), and never the empty background.
float unlike(uint a, Leads la, uint b, Leads lb, float alike) {
    float d = 0.0;
    for (uint e = 0; e < 4u; ++e) { const float2 off = abs(la.at[e] - lb.at[e]); d = max(d, max(off.x, off.y)); }
    return a == b ? d : (a == kNothing) != (b == kNothing) ? 1e6 : min(d, 1e5) + 1.01 * alike;
}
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

#ifdef LISTS_THINGS  // after moves.slang
// What a pixel of a view in the middle shows moves by, from the opening to the close; and whether it doesn't go straight. `ways`, `depths`: of
// what bends, from here to the two ends (shapeWays, bentWay).
float2 wayOver(Posed* posed, uint set, float2 at, float depth, float4 ways, float2 depths, Ways* waysTo, out bool curved, out float2 from) {
    curved = false;
    from = float2(0.0);
    if (posesIn(set) < 2u) return float2(0.0);
    float2 to;
    if (bends(set)) {
        waysTo[uint(at.y) * posed->size.x + uint(at.x)].packed = uint3(packHalf2(ways.x, ways.y), packHalf2(ways.z, ways.w), packHalf2(depths.x, depths.y));
        from = ways.xy;
        to = ways.zw;
    } else {
        PoseRows* rows = rowsOf(posed) + (set & 0xffffffu);
        from = goes(rows[0], at, depth).xy - at;
        to = goes(rows[posesIn(set) - 1u], at, depth).xy - at;
    }
    curved = (!bends(set) && !goesStraight(set)) || any(abs(from + to) > 1.0);
    return clamp(to - from, -8192.0, 8192.0);
}
// A tile's own, by the 256 threads of a group, each with a pixel: its motion in sharedMotion, its thing and depth here. What is
// taken: the longest motion's, then each time what is farthest from those taken; of equals the last pixel, so nothing depends
// on timing. `middle`: the tile's.
groupshared uint sharedSet[256];
groupshared float sharedDepth[256];
groupshared uint sharedBent[8];  // a bit a pixel: it doesn't go straight
groupshared uint sharedSplit[8];  // and one: it shows more than one thing
groupshared uint sharedMixed;
groupshared Leads sharedLeads;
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
// The tile's squares, once each thread has its thing and depth. `to`: the tile's first.
void keepBlocks(uint i, bool ours, Block* to) {
    const uint first = i & ~0x33u, block = (i >> 6u) * 4u + (i >> 2u & 3u), set = sharedSet[i];
    const float z = sharedDepth[i], other = sharedDepth[first];
    if (i == 0u) sharedMixed = 0u;
    GroupMemoryBarrierWithGroupSync();
    const bool one = ours && (sharedSplit[i / 32u] >> (i % 32u) & 1u) == 0u && !bends(set) && set == sharedSet[first] && abs(z - other) <= 0.05 * max(z, other);
    if (!one) InterlockedOr(sharedMixed, 1u << block);
    GroupMemoryBarrierWithGroupSync();
    if (i != first) return;
    to[block].set = (sharedMixed >> block & 1u) != 0u ? kMixed : set;
    to[block].z = z;
}
void listThings(uint i, bool ours, bool curved, float2 middle, Posed* posed, Things* to) {
    PoseRows* rows = rowsOf(posed);
    const uint set = sharedSet[i];
    const float z = sharedDepth[i];
    const float2 v = unpacked(sharedMotion[i]);
    // Where this pixel's depth leads from the tile's middle, at the moments asked.
    Leads leads = leadsOf(rows, ours ? set : kNothing, z, unpacked(asuint(z)), v, middle);
    if (i == 0u) { sharedCurved = 0u; sharedLongest = 0u; }
    if (i < kMost) sharedNear[i] = 0u;
    pickThread(i, ours, length(v));
    float apart = 1e30;
    uint n = 0u, mine = 0u, more = 0u;
    while (n < kMost && sharedTie != 0u) {
        const uint taken = sharedTie - 1u;
        if (i == taken) {
            sharedLeads = leads;
            const float way = posesIn(set) > 1u && !bends(set) ? wayOf(rows, set, middle, z) : length(v);
            to->v[n] = sharedMotion[i];
            to->set[n] = set;
            to->z[n] = z;
            to->way[n] = way;
            InterlockedMax(sharedLongest, asuint(way));
        }
        GroupMemoryBarrierWithGroupSync();
        const float d = unlike(set, leads, sharedSet[taken], sharedLeads, posed->tolerance);
        if (d < apart) { apart = d; mine = n; }
        ++n;
        pickThread(i, ours, apart);
        if (asfloat(sharedBest) <= posed->tolerance) break;
        if (n == kMost) more = kMore;
    }
    if (ours && !bends(set)) InterlockedMax(sharedNear[mine], asuint(max(z, 0.0)));
    if (ours && bends(set)) InterlockedMax(sharedNear[mine], asuint(1.0));  // what bends may come nearer than here
    if (ours && curved) InterlockedOr(sharedCurved, kCurved << mine);
    GroupMemoryBarrierWithGroupSync();
    if (i < n) to->near[i] = asfloat(sharedNear[i]);
    if (i == 0u) { to->longest = asfloat(sharedLongest); to->n = n | sharedCurved | more | sharedFlags; }
}
#endif
