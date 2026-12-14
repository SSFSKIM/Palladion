#define VIEW_RESOLVE
#include "tier1_list.slang"

// One 32-lane group per ticket. Reuse the Resolve push: heads points at
// this page of (pixel, head) tickets, firstRow is the page's capacity.
groupshared uint tailOrder[TAIL_LIMIT];
#include "tail_order.slang"

[shader("compute")]
[numthreads(32, 1, 1)]
void csTail(uint3 gid : SV_GroupID) {
    if (gid.x >= gRes.firstRow || gid.y != 0 || gid.z != 0) return;
    uint lane = WaveGetLaneIndex();
    uint pixel = gRes.heads[2 * gid.x];
    uint head = gRes.heads[2 * gid.x + 1];
    int2 p = int2(pixel % gRes.width, pixel / gRes.width);
    uint count = 0;
    if (lane == 0) count = tailGather(head, TAIL_LIMIT);
    count = WaveReadLaneAt(count, 0u);
    if (count == 0) {
        if (lane == 0) gRes.report->truncated.max(1u);
        return;
    }
    AllMemoryBarrierWithGroupSync();
    uint extent = tailExtent(count);
    for (uint i = lane; i < extent; i += 32) {
        if (i < count) tailDepths(tailOrder[i]);
        else tailOrder[i] = 0;
    }
    AllMemoryBarrierWithGroupSync();

    Acc acc = emptyAcc();
    uint layers = 0;
    for (uint sampleIndex = 0; sampleIndex < 4; ++sampleIndex) {
        for (uint span = 2; span <= extent; span *= 2) {
            for (uint step = span / 2; step != 0; step /= 2) {
                for (uint pair = lane; pair < extent / 2; pair += 32)
                    tailCompare(pair, span, step, sampleIndex);
                GroupMemoryBarrierWithGroupSync();
            }
        }
        if (lane == sampleIndex) layers = tailFold(sampleIndex, extent, acc);
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane >= 4) return;
    uint s = lane, b = 0;
    // The opaque end, combine and stores come from the same source as csResolve.
