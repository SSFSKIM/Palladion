// The distinct motions of those that a group's threads hold (shutter.slang; view3d/motion.slang makes a tile's own).
#pragma once
#include "../tier1/half16.slang"

static const uint kMost = 8u;
struct List {
    uint n;  // bit 31: some pixel of the transparent layer itself
    float longest;
    uint v[kMost];
};
uint packed(float2 v) { return packHalf2(v.x, v.y); }
float2 unpacked(uint v) { return unpackHalf2(v); }
// How far two motions are from each other, in px. What stands still, whose motion is zero exactly, and what creeps past it
// are kept apart sooner than two that move: one's edge is seen to blur against the other's sharp light.
float between(float2 a, float2 b) { return distance(a, b) * (all(a == 0.0) != all(b == 0.0) ? 8.0 : 1.0); }

// The longest, then each time the one farthest from those taken; of equal ones the largest code, so the order in which
// they arrived does not matter.
groupshared uint sharedMotion[256];
groupshared float sharedApart[256];
groupshared uint sharedBest, sharedTie, sharedGlass;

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
    if (i == 0u) { to->longest = longest; to->n = n | sharedGlass << 31u; }
}

// The trial fold's (shutter_fold.slang). How a tile's motions vary over it: at its middle, and what 8 px across and down add;
// and how its way through the shutter bends, the mean over the tile: at `t` of the shutter a surface is
// 2 (t - 1/4) motion + (t - 1/4)^2 bend from where the first view, which stands at a quarter, shows it.
struct Fit { uint middle, across, down, bend; };
float2 fitted(Fit f, uint2 place) {
    const float2 at = (float2(place) - 7.5) / 8.0;
    return unpacked(f.middle) + unpacked(f.across) * at.x + unpacked(f.down) * at.y;
}
groupshared float2 rowLow[16], rowHigh[16], rowSum[16], rowAcross[16];
groupshared float rowLongest[16];
groupshared uint rowCode[16], rowHas[16], groupAlone;
groupshared float2 sharedBend[256], rowBend[16];
// distinct() for the tiles whose motions all count as one, in one turn; false: the others, for distinct(). And the fit.
bool together(uint i, float tolerance, List* to, Fit* fit) {
    if (i < 16u) {
        float2 low = float2(1e30), high = float2(-1e30), sum = float2(0), across = float2(0), bend = float2(0);
        float longest = -1.0;
        uint code = 0u, has = 0u;
        for (uint k = 0; k < 16u; ++k) {
            const uint word = sharedMotion[16u * i + k];
            const float2 v = unpacked(word);
            low = min(low, v), high = max(high, v);
            sum += v, across += v * (float(k) - 7.5), bend += sharedBend[16u * i + k];
            const float far = length(v);
            if (far > longest) longest = far, code = word;
            has |= any(v != 0.0) ? 1u : 2u;
        }
        rowLow[i] = low, rowHigh[i] = high, rowSum[i] = sum, rowAcross[i] = across, rowBend[i] = bend;
        rowLongest[i] = longest, rowCode[i] = code, rowHas[i] = has;
    }
    GroupMemoryBarrierWithGroupSync();
    if (i == 0u) {
        float2 low = float2(1e30), high = float2(-1e30), sum = float2(0), across = float2(0), down = float2(0), bend = float2(0);
        float longest = -1.0;
        uint code = 0u, has = 0u;
        for (uint k = 0; k < 16u; ++k) {
            low = min(low, rowLow[k]), high = max(high, rowHigh[k]);
            sum += rowSum[k], across += rowAcross[k], down += rowSum[k] * (float(k) - 7.5), bend += rowBend[k];
            if (rowLongest[k] > longest) longest = rowLongest[k], code = rowCode[k];
            has |= rowHas[k];
        }
        const bool alone = distance(low, high) * (has == 3u ? 8.0 : 1.0) <= tolerance;
        groupAlone = alone ? 1u : 0u;
        if (alone) { to->v[0] = code; to->longest = longest; to->n = 1u | sharedGlass << 31u; }
        // The sum of the squares of a row's 16 distances from the middle is 340.
        fit->middle = packed(sum / 256.0);
        fit->across = packed(across * (8.0 / 5440.0));
        fit->down = packed(down * (8.0 / 5440.0));
        fit->bend = packed(bend / 256.0);
    }
    GroupMemoryBarrierWithGroupSync();
    return groupAlone != 0u;
}
