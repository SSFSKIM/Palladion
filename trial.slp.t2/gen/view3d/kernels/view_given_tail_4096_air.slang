#define GLASS_AIR
#define VIEW_GLASS
#define VIEW_GIVEN
#define VIEW_PLACES
#define TAIL_LIMIT 4096u
#define VIEW_RESOLVE
#include "tier1_list.slang"

// One 32-thread group per ticket. firstRow is this page's capacity;
// width is its ticket offset in words. The true width lives in step.
groupshared uint groupWords[TAIL_LIMIT];
#ifdef VIEW_PLACES
#if TAIL_LIMIT <= 512
#define TAIL_KEY 7  // the samples go beside the place in the permutation
#else
#define TAIL_KEY 8
#endif
#else
#define TAIL_KEY 5
#endif
#if TAIL_LIMIT <= 512
// At most 16 KiB including the permutation: Metal's shader validation takes as much again, and a group has 32.
groupshared uint tailKeys[TAIL_KEY * TAIL_LIMIT];
#else
// Only for the largest class: the permutation alone is 16 KiB.
// Reuse the now-dead head and count planes before the tickets. The
// argument writer clamps active groups to the number of slices.
#define tailKeys gRes.heads
#endif
#include "tail_order.slang"
#include "resolve_pixel.slang"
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
    start = TAIL_KEY * TAIL_LIMIT * gid.x;
#endif
    // Coordinate the whole workgroup even if it spans partial subgroups.
    // Borrow slot 0 for the count, then restore the head from the ticket.
    if (lane == 0) {
#ifdef VIEW_PLACES
        uint gathered = tailGather(head, TAIL_LIMIT, p);
#else
        uint gathered = tailGather(head, TAIL_LIMIT);
#endif
        groupWords[0] = gathered;
#ifdef VIEW_PLACES
        if (gathered == 0 && head != 0) gRes.report->truncated.max(1u);  // with no link the pool refused all that had no place
#else
        if (gathered == 0) gRes.report->truncated.max(1u);
#endif
    }
    AllMemoryBarrierWithGroupSync();
    uint count = groupWords[0];
    GroupMemoryBarrierWithGroupSync();
    if (count == 0) return;
#ifdef VIEW_PLACES
    if (lane == 0) groupWords[0] = seenNear(p, 0);
#else
    if (lane == 0) groupWords[0] = head;
#endif
    uint extent = tailExtent(count);
    Acc acc = startSample(p, lane);
    uint layers = 0;
    for (uint i = lane; i < extent; i += 32) {
        if (i < count) tailDepths(i, start);
        else groupWords[i] = 0;
    }
    AllMemoryBarrierWithGroupSync();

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

    // The final sort barrier frees the index array. Reuse its first
    // words for the four samples (resolve_store.slang; still 16 KiB at
    // the largest class). The four owners need not be in one wave.
    uint front = kNoDraw;
    if (lane < 4) front = finishSample(0, p, lane, acc, layers);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0) finishPixel(0, p, front);
}
