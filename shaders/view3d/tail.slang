#define VIEW_RESOLVE
#include "tier1_list.slang"

// One 32-thread group per ticket. firstRow is this page's capacity;
// width is its ticket offset in words. The true width lives in step.
groupshared uint groupWords[TAIL_LIMIT];
#if TAIL_LIMIT <= 512
// At most 12 KiB for keys and permutation, 128 bytes for votes.
groupshared uint inversions[32];
groupshared uint tailKeys[5 * TAIL_LIMIT];
#else
// Only for the largest class: the permutation alone is 16 KiB.
// Reuse the now-dead head and count planes before the tickets. The
// argument writer clamps active groups to the number of slices.
#define tailKeys gRes.heads
#endif
#include "tail_order.slang"
#include "resolve_store.slang"

[shader("compute")]
[numthreads(32, 1, 1)]
void csTail(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    if (gid.x >= gRes.firstRow || gid.y != 0 || gid.z != 0) return;
    uint ticket = gRes.width + 2 * gid.x;
    uint pixel = gRes.heads[ticket];
    uint head = gRes.heads[ticket + 1];
    uint width = gScene.step[0].size.x;
    int2 p = int2(pixel % width, pixel / width);
    uint start = 0;
#if TAIL_LIMIT > 512
    start = 5 * TAIL_LIMIT * gid.x;
#endif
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
        if (i < count) tailDepths(i, start);
        else groupWords[i] = 0;
    }
    AllMemoryBarrierWithGroupSync();

    Acc acc = emptyAcc();
    uint layers = 0;
    // Sample zero is always sorted. Reuse only a proved order, never
    // the sample's colour or coverage. At 4096 keep the 16 KiB ceiling.
    uint crossed = 14u;
    for (uint sampleIndex = 0; sampleIndex < 4; ++sampleIndex) {
        if (sampleIndex != 0 && (crossed & (1u << sampleIndex)) == 0) continue;
        for (uint span = 2; span <= extent; span *= 2) {
            for (uint step = span / 2; step != 0; step /= 2) {
                for (uint pair = lane; pair < extent / 2; pair += 32)
                    tailCompare(pair, span, step, sampleIndex);
                GroupMemoryBarrierWithGroupSync();
            }
        }
#if TAIL_LIMIT <= 512
        if (sampleIndex == 0) {
            inversions[lane] = tailInversions(count, lane);
            GroupMemoryBarrierWithGroupSync();
            crossed = 0;
            for (uint i = 0; i < 32; ++i) crossed |= inversions[i];
        }
#endif
        // All lanes computed the same mask, even on partial subgroups.
        // Fold all compatible samples before a later sort mutates the list.
        bool owner = sampleIndex == 0 ? (lane < 4 && (crossed & (1u << lane)) == 0) : lane == sampleIndex;
        if (owner) layers = tailFold(lane, extent, acc);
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
