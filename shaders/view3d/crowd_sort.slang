// Pairs of a key and what it stands for, in the order of the keys and, of equal ones, as they were: eight bits a pass, 256
// pairs a group. For each pass, sortCount, sortBlocks, sortBefore, sortMove, which leaves the result in `to`.
struct Pair { uint key, value; };
struct Push {
    Pair* from;
    Pair* to;
    uint* table;  // for each digit and group how many there are, and after them how many lie before those
    uint* sums;   // of each kEntries of its first half
    uint n, shift;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;
static const uint kGroup = 256, kEach = 4, kEntries = kGroup * kEach;
uint groupsOf() { return (gPush.n + kGroup - 1) / kGroup; }
uint entries() { return 256 * groupsOf(); }

groupshared uint gBins[256];
[numthreads(kGroup, 1, 1)]
void sortCount(uint3 id : SV_DispatchThreadID, uint t : SV_GroupIndex, uint3 group : SV_GroupID) {
    gBins[t] = 0;
    GroupMemoryBarrierWithGroupSync();
    if (id.x < gPush.n) InterlockedAdd(gBins[gPush.from[id.x].key >> gPush.shift & 255], 1u);
    GroupMemoryBarrierWithGroupSync();
    gPush.table[t * groupsOf() + group.x] = gBins[t];
}

// Every thread's number, and after `summed` the sum of those of the threads before it.
groupshared uint gSum[kGroup];
uint summed(uint t) {  // the sum of all
    [ForceUnroll] for (uint d = 1; d < kGroup; d *= 2) {
        GroupMemoryBarrierWithGroupSync();
        if ((t & d) != 0) gSum[t] += gSum[(t & ~(2 * d - 1)) + d - 1];
    }
    GroupMemoryBarrierWithGroupSync();
    return gSum[kGroup - 1];
}
[numthreads(kGroup, 1, 1)]
void sortBlocks(uint t : SV_GroupIndex, uint3 group : SV_GroupID) {
    const uint n = entries(), at = group.x * kEntries + t * kEach;
    uint s = 0;
    for (uint k = 0; k < kEach; ++k) s += at + k < n ? gPush.table[at + k] : 0;
    gSum[t] = s;
    const uint all = summed(t);
    if (t == 0) gPush.sums[group.x] = all;
}
[numthreads(kGroup, 1, 1)]
void sortBefore(uint t : SV_GroupIndex, uint3 group : SV_GroupID) {
    // What the blocks before this one hold.
    uint before = 0;
    for (uint k = t; k < group.x; k += kGroup) before += gPush.sums[k];
    gSum[t] = before;
    before = summed(t);
    GroupMemoryBarrierWithGroupSync();
    const uint n = entries(), at = group.x * kEntries + t * kEach;
    uint v[kEach], s = 0;
    for (uint k = 0; k < kEach; ++k) v[k] = at + k < n ? gPush.table[at + k] : 0, s += v[k];
    gSum[t] = s;
    summed(t);
    before += gSum[t] - s;
    for (uint k = 0; k < kEach && at + k < n; ++k) gPush.table[n + at + k] = before, before += v[k];
}

groupshared uint gDigit[kGroup];
[numthreads(kGroup, 1, 1)]
void sortMove(uint3 id : SV_DispatchThreadID, uint t : SV_GroupIndex, uint3 group : SV_GroupID) {
    const bool there = id.x < gPush.n;
    Pair p = {};
    if (there) p = gPush.from[id.x];
    const uint digit = there ? p.key >> gPush.shift & 255 : 256;
    gDigit[t] = digit;
    GroupMemoryBarrierWithGroupSync();
    if (!there) return;
    uint rank = 0;
    for (uint k = 0; k < t; ++k) rank += gDigit[k] == digit ? 1 : 0;
    gPush.to[gPush.table[entries() + digit * groupsOf() + group.x] + rank] = p;
}
