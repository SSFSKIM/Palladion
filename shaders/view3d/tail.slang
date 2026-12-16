#define VIEW_RESOLVE
#include "tier1_list.slang"

// One 32-thread group per ticket. firstRow is this page's capacity;
// width is its ticket offset in words. The true width lives in step.
groupshared uint groupWords[TAIL_LIMIT];
#if TAIL_LIMIT <= 512
// At most 12 KiB including the permutation.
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
#if defined(VIEW_PAIRED) && TAIL_LIMIT == 32
    if (lane == 0) {
        uint full = 1;
        for (uint i = 0; i < count; ++i)
            if ((nodeAt(groupWords[i])[7] & 15u) != 15u) full = 0;
        uint stages = extent == 32 ? 15u : 10u;
        uint pairs = 2 * extent * stages;
        uint barriers = 8 + 4 * stages;
        Atomic<uint>* stats = (Atomic<uint>*)gRes.report + 22;
        stats[0].add(1u);
        stats[1].add(4 * count);
        stats[2].add(4 * count);
        stats[3].add(pairs);
        stats[4].add(pairs);
        stats[5].add(barriers);
        stats[6].add(barriers);
        stats[7].add(full);
    }
    GroupMemoryBarrierWithGroupSync();
#endif
    for (uint i = lane; i < extent; i += 32) {
        if (i < count) tailDepths(i, start);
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
        if (lane == sampleIndex) layers = tailFold(sampleIndex, extent, acc, p);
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
