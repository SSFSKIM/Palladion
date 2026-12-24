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

// The trial fold's (shutter_fold.slang). How a tile's motions vary over it: at its middle, and what 8 px across and down add,
// by least squares over the pixels that show something. Empty background is one colour: whatever its motion is taken for, it
// looks the same, so it goes along with what else a tile has.
struct Fit { uint middle, across, down; };
float2 fitted(Fit f, uint2 place) {
    const float2 at = (float2(place) - 7.5) / 8.0;
    return unpacked(f.middle) + unpacked(f.across) * at.x + unpacked(f.down) * at.y;
}
// Of a list's n. VOID: a zero motion in it is empty background's alone. UNFIT: some pixel's motion is not the fit's, by more
// than kUnfit px over half the shutter.
static const uint VOID = 1u << 29u, UNFIT = 1u << 28u;
static const float kUnfit = 1.0 / 16.0;
groupshared uint sharedShown[256];  // whether a pixel shows something
struct Row { float2 low, high, v, xv; float n, x, xx, longest; uint code, has; };
groupshared Row rows[16];
groupshared uint groupAlone, groupVoid, groupOff;
groupshared Fit groupFit;
// distinct() for the tiles whose motions all count as one, in one turn; false: the others, for distinct(). And the fit.
bool together(uint i, float tolerance, List* to, Fit* fit) {
    if (i < 16u) {
        Row r = {float2(1e30), float2(-1e30), float2(0), float2(0), 0.0, 0.0, 0.0, -1.0, 0u, 0u};
        for (uint k = 0; k < 16u; ++k) {
            if (sharedShown[16u * i + k] == 0u) { r.has |= 4u; continue; }
            const uint word = sharedMotion[16u * i + k];
            const float2 v = unpacked(word);
            const float x = float(k) - 7.5, far = length(v);
            r.low = min(r.low, v), r.high = max(r.high, v);
            r.v += v, r.xv += x * v;
            r.n += 1.0, r.x += x, r.xx += x * x;
            if (far > r.longest) r.longest = far, r.code = word;
            r.has |= any(v != 0.0) ? 1u : 2u;
        }
        rows[i] = r;
    }
    GroupMemoryBarrierWithGroupSync();
    if (i == 0u) {
        Row all = {float2(1e30), float2(-1e30), float2(0), float2(0), 0.0, 0.0, 0.0, 0.0, 0u, 0u};
        float2 yv = float2(0);
        float y = 0.0, yy = 0.0, xy = 0.0;
        for (uint k = 0; k < 16u; ++k) {
            const Row r = rows[k];
            const float at = float(k) - 7.5;
            all.low = min(all.low, r.low), all.high = max(all.high, r.high);
            all.v += r.v, all.xv += r.xv, all.n += r.n, all.x += r.x, all.xx += r.xx;
            yv += at * r.v, y += at * r.n, yy += at * at * r.n, xy += at * r.x;
            if (r.longest > all.longest) all.longest = r.longest, all.code = r.code;
            all.has |= r.has;
        }
        const bool nothing = all.n == 0.0, empties = (all.has & 4u) != 0u;
        const bool alone = nothing || distance(all.low, all.high) * ((all.has & 3u) == 3u ? 8.0 : 1.0) <= tolerance;
        groupAlone = alone ? 1u : 0u;
        groupVoid = empties && (all.has & 2u) == 0u ? VOID : 0u;
        if (alone) {
            const bool two = empties && all.code != 0u;
            to->v[0] = all.code;
            if (two) to->v[1] = 0u;
            to->longest = all.longest;
            to->n = (two ? 2u : 1u) | groupVoid | sharedGlass << 31u;
        }
        const float n = max(all.n, 1.0), kLoose = 16.0;  // keeps a line's fit from tilting across it
        const float2 v = all.v / n;
        const float mx = all.x / n, my = y / n, xx = all.xx - n * mx * mx + kLoose, yy_ = yy - n * my * my + kLoose, xy_ = xy - n * mx * my;
        const float2 xv = all.xv - mx * all.v, yv_ = yv - my * all.v;
        const float over = 1.0 / (xx * yy_ - xy_ * xy_);
        const float2 across = (yy_ * xv - xy_ * yv_) * over, down = (xx * yv_ - xy_ * xv) * over;
        groupFit.middle = packed(v - across * mx - down * my);
        groupFit.across = packed(across * 8.0);
        groupFit.down = packed(down * 8.0);
        *fit = groupFit;
        groupOff = 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    return groupAlone != 0u;
}
// After it, and after distinct() where that was wanted: what a list's n says besides.
void judge(uint i, List* to) {
    if (sharedShown[i] != 0u && any(abs(unpacked(sharedMotion[i]) - fitted(groupFit, uint2(i % 16u, i / 16u))) > kUnfit)) InterlockedOr(groupOff, UNFIT);
    GroupMemoryBarrierWithGroupSync();
    if (i == 0u) to->n |= groupVoid | groupOff;
}
