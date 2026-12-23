#define VIEW_RESOLVE
#include "tier1_list.slang"
// Lists of nine to 32 links, four pixels to a group and eight threads to each: walking a list is one load after another,
// so a group spends most of its time waiting, and four lists wait together. Lists of 33 to 128 links, whose sort outweighs
// the walk, have a group each (bind.py; two or four of them to a group took 4 and 25 % longer on an L4). The four samples
// of a pixel nearly always see its fragments in one order: they are sorted once, by sample 0, and a sample is sorted again
// only where that order proves to be another than its own. inFront is a total order, so the sequence is the one that a
// sort of its own gives.
//
// firstRow is the page's tickets and width the first one's place in words. The true width lives in step.
#ifndef TAIL_LINKS
#define TAIL_LINKS 32
#define TAIL_PIXELS 4
#endif
static const uint kLinks = TAIL_LINKS, kPixels = TAIL_PIXELS, kThreads = 32 / TAIL_PIXELS;
groupshared uint groupWords[20 * kPixels];           // resolve_store.slang's
groupshared uint groupNode[kLinks * kPixels];        // the walk's nodes; then a fragment's coverage
groupshared uint groupDepth[4 * kLinks * kPixels];   // a fragment's depth at each sample
groupshared uint groupId[kLinks * kPixels], groupRg[kLinks * kPixels], groupBa[kLinks * kPixels];
groupshared uint groupOrder[kLinks * kPixels];       // from the front: one more than a fragment's place, 0 past the end
groupshared uint groupCount[kPixels];
groupshared uint groupWrong[kPixels];                // the samples that a pixel's order is wrong for
groupshared float groupSolid[4 * 32];                // a thread's, by sample: the nearest depth of what lets nothing through
groupshared uint groupKept[kPixels * kLinks / 32];   // the fragments that something is seen of
#include "resolve_pixel.slang"
#include "resolve_store.slang"
#include "fours_order.slang"

void sort(uint start, uint thread, uint extent, uint s, bool ours) {
    for (uint span = 2; span <= extent; span *= 2)
        for (uint step = span / 2; step != 0; step /= 2) {
            if (ours) for (uint pair = thread; pair < extent / 2; pair += kThreads) exchange(start, pair, span, step, s);
            GroupMemoryBarrierWithGroupSync();
        }
}

// The width of the network that sorts the longest of the group's lists.
uint extentOf() {
    uint most = 1, extent = 1;
    [ForceUnroll] for (uint k = 0; k < kPixels; ++k) most = max(most, groupCount[k]);
    while (extent < most) extent *= 2;
    return extent;
}

[shader("compute")]
[numthreads(32, 1, 1)]
void csTail(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint local = lane / kThreads, thread = lane % kThreads, start = kLinks * local;
    const uint ticket = kPixels * gid.x + local;
    uint pixel = 0, head = 0;  // no list: past the page, or past what was granted
    if (ticket < gRes.firstRow) {
        pixel = gRes.heads[gRes.width + 2 * ticket];
        head = gRes.heads[gRes.width + 2 * ticket + 1];
    }
    const uint width = gScene.step[0].size.x;
    const int2 p = int2(pixel % width, pixel / width);
    if (thread == 0) {
        uint n = 0;
        for (uint cur = head; cur != 0; cur = gRes.nodes[8 * (cur - 1)]) {
            if (n == kLinks) {  // never of a ticket's: its links were counted
                gRes.report->truncated.max(1u);
                n = 0;
                break;
            }
            groupNode[start + n++] = cur;
        }
        groupCount[local] = n;
        groupWrong[local] = 0;
        for (uint k = 0; k < kLinks / 32; ++k) groupKept[kLinks / 32 * local + k] = 0;
    }
    GroupMemoryBarrierWithGroupSync();
    uint count = groupCount[local], extent = extentOf();
    float4 solid = float4(0.0);
    for (uint i = thread; i < extent; i += kThreads) solid = max(solid, takeFragment(start, i, count));
    [ForceUnroll] for (uint s = 0; s < 4; ++s) groupSolid[4 * lane + s] = solid[s];
    GroupMemoryBarrierWithGroupSync();
    // What lies behind something that lets nothing through adds nothing, so it is not sorted either.
    float most = 0.0;
    [ForceUnroll] for (uint k = 0; k < 32; ++k)
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            most = max(most, groupSolid[4 * k + s]);
            if (k / kThreads == local) solid[s] = max(solid[s], groupSolid[4 * k + s]);
        }
    if (most > 0.0) {
        for (uint i = thread; i < count; i += kThreads) {
            if (seenBefore(start + i, solid)) InterlockedOr(groupKept[kLinks / 32 * local + i / 32], 1u << (i % 32));
            groupOrder[start + i] = 0;
        }
        GroupMemoryBarrierWithGroupSync();
        for (uint i = thread; i < count; i += kThreads) {
            const uint word = groupKept[kLinks / 32 * local + i / 32];
            if ((word >> (i % 32) & 1u) == 0) continue;
            uint before = countbits(word & ((1u << (i % 32)) - 1u));
            for (uint k = 0; k < i / 32; ++k) before += countbits(groupKept[kLinks / 32 * local + k]);
            groupOrder[start + before] = i + 1;
        }
        if (thread == 0) {
            uint n = 0;
            for (uint k = 0; k < kLinks / 32; ++k) n += countbits(groupKept[kLinks / 32 * local + k]);
            groupCount[local] = n;
        }
        GroupMemoryBarrierWithGroupSync();
        count = groupCount[local], extent = extentOf();
    }
    sort(start, thread, extent, 0, true);

    const bool folds = thread < 4 && count != 0;
    uint front = kNoDraw;
    if (folds) {
        Acc acc = emptyAcc();
        const uint layers = foldOrder(start, count, thread, acc);
        if (layers == kMisplaced) InterlockedOr(groupWrong[local], 1u << thread);
        else front = finishSample(20 * local, p, thread, acc, layers);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint mine = groupWrong[local];
    uint any = 0;
    [ForceUnroll] for (uint k = 0; k < kPixels; ++k) any |= groupWrong[k];
    if (any != 0)
        for (uint s = 1; s < 4; ++s) {
            if ((any >> s & 1u) == 0) continue;
            const bool again = (mine >> s & 1u) != 0;
            sort(start, thread, extent, s, again);
            if (again && folds && thread == s) {
                Acc acc = emptyAcc();
                const uint layers = foldOrder(start, count, s, acc);
                front = finishSample(20 * local, p, s, acc, layers);
            }
            GroupMemoryBarrierWithGroupSync();
        }
    if (thread == 0 && count != 0) finishPixel(20 * local, p, front);
}
