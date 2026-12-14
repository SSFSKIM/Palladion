#define VIEW_RESOLVE
#include "tier1_list.slang"

// One 32-lane group per ticket. Reuse the Resolve push: heads points at
// this page of (pixel, head) tickets, firstRow is the page's capacity.
groupshared uint groupWords[TAIL_LIMIT];
#include "tail_order.slang"
#include "resolve_store.slang"

[shader("compute")]
[numthreads(32, 1, 1)]
void csTail(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    if (gid.x >= gRes.firstRow || gid.y != 0 || gid.z != 0) return;
    uint pixel = gRes.heads[2 * gid.x];
    uint head = gRes.heads[2 * gid.x + 1];
    int2 p = int2(pixel % gRes.width, pixel / gRes.width);
    // Coordinate the whole workgroup even if it spans partial subgroups.
    // Borrow slot 0 for the count, then restore the head from the ticket.
    if (lane == 0) {
        uint gathered = tailGather(head, TAIL_LIMIT);
        groupWords[0] = gathered;
        if (gathered == 0) gRes.report->truncated.max(1u);
    }
    AllMemoryBarrierWithGroupSync();
    uint count = groupWords[0];
    GroupMemoryBarrierWithGroupSync();
    if (count == 0) return;
    if (lane == 0) groupWords[0] = head;
    uint extent = tailExtent(count);
    for (uint i = lane; i < extent; i += 32) {
        if (i < count) tailDepths(groupWords[i]);
        else groupWords[i] = 0;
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

    // The final sort barrier frees the index array. Reuse the first
    // 20 words for four samples and their layer counts (still 16 KiB
    // at the largest class). The four owners need not be in one wave.
    uint front = kNoDraw;
    if (lane < 4) front = finishSample(0, p, lane, acc, layers);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0) finishPixel(0, p, front);
}
