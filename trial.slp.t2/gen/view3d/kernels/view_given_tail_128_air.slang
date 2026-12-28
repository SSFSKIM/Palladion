#define GLASS_AIR
#define VIEW_GLASS
#define VIEW_GIVEN
#define VIEW_PLACES
#define TAIL_LINKS 128
#define TAIL_PIXELS 1
#define VIEW_RESOLVE
#include "tier1_list.slang"
// Lists of nine to 32 links, four pixels to a group and eight threads to each. Walking a list is one load after another,
// so a group spends most of its time waiting, and four lists wait together. Lists of 33 to 128 links, whose sort outweighs
// the walk, have a group each (bind.py; two and four of them to a group took 4 and 25 % longer on an L4). The four samples
// of a pixel nearly always see its fragments in one order: they are sorted once, by sample 0, and a sample is sorted again
// only where a neighbour in that order is out of place for it. inFront is a total order, so the sequence is the one that a
// sort of its own gives.
//
// firstRow is the page's tickets and width the first one's place in words. The true width lives in step.
#ifndef TAIL_LINKS
#define TAIL_LINKS 32
#define TAIL_PIXELS 4
#endif
static const uint kLinks = TAIL_LINKS, kPixels = TAIL_PIXELS, kThreads = 32 / TAIL_PIXELS;
groupshared uint groupWords[kPixelWords * kPixels];           // resolve_store.slang's
groupshared uint groupNode[kLinks * kPixels];        // the walk's nodes; then a fragment's coverage
groupshared uint groupDepth[4 * kLinks * kPixels];   // a fragment's depth at each sample
groupshared uint groupId[kLinks * kPixels], groupRg[kLinks * kPixels], groupBa[kLinks * kPixels];
groupshared uint groupOrder[kLinks * kPixels];       // from the front: one more than a fragment's place, 0 past the end
groupshared uint groupCount[kPixels];
groupshared uint groupWrong[32];                     // a thread's samples that the order is wrong for
#include "resolve_pixel.slang"
#include "resolve_store.slang"
#ifdef VIEW_PLACES
#include "seen.slang"
#endif
#include "fours_order.slang"

void sort(uint start, uint thread, uint extent, uint s, bool ours) {
    for (uint span = 2; span <= extent; span *= 2)
        for (uint step = span / 2; step != 0; step /= 2) {
            if (ours) for (uint pair = thread; pair < extent / 2; pair += kThreads) exchange(start, pair, span, step, s);
            GroupMemoryBarrierWithGroupSync();
        }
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
#ifdef VIEW_PLACES
    if (head != 0 && thread < kNear) groupNode[start + thread] = seenNear(p, thread);  // these lists are longer than kNear
#endif
    if (thread == 0) {
        uint n = 0;
#ifdef VIEW_PLACES
        if (head != 0) n = kNear;
        for (uint cur = head; cur != 0; cur = seenNext(cur)) {
#else
        for (uint cur = head; cur != 0; cur = gRes.nodes[8 * (cur - 1)]) {
#endif
            if (n == kLinks) {  // never of a ticket's: its links were counted
                gRes.report->truncated.max(1u);
                n = 0;
                break;
            }
#ifdef VIEW_PLACES
            groupNode[start + n++] = seenFar(cur);
#else
            groupNode[start + n++] = cur;
#endif
        }
        groupCount[local] = n;
    }
    GroupMemoryBarrierWithGroupSync();
    const uint count = groupCount[local];
    uint most = 1;
    [ForceUnroll] for (uint k = 0; k < kPixels; ++k) most = max(most, groupCount[k]);
    uint extent = 1;
    while (extent < most) extent *= 2;
    for (uint i = thread; i < extent; i += kThreads) takeFragment(start, i, count);
    GroupMemoryBarrierWithGroupSync();
    sort(start, thread, extent, 0, true);

    uint wrong = 0;
    for (uint i = thread; i + 1 < count; i += kThreads) wrong |= misplaced(start, i);
    groupWrong[lane] = wrong;
    GroupMemoryBarrierWithGroupSync();
    uint mine = 0, any = 0;
    [ForceUnroll] for (uint k = 0; k < 32; ++k) {
        any |= groupWrong[k];
        if (k / kThreads == local) mine |= groupWrong[k];
    }

    const bool folds = thread < 4 && count != 0;
    uint front = kNoDraw;
    if (folds && (mine >> thread & 1u) == 0) {
        Acc acc = startSample(p, thread);
        const uint layers = foldOrder(start, count, thread, acc);
        front = finishSample(kPixelWords * local, p, thread, acc, layers);
    }
    GroupMemoryBarrierWithGroupSync();
    if (any != 0)
        for (uint s = 1; s < 4; ++s) {
            if ((any >> s & 1u) == 0) continue;
            const bool again = (mine >> s & 1u) != 0;
            sort(start, thread, extent, s, again);
            if (again && folds && thread == s) {
                Acc acc = startSample(p, s);
                const uint layers = foldOrder(start, count, s, acc);
                front = finishSample(kPixelWords * local, p, s, acc, layers);
            }
            GroupMemoryBarrierWithGroupSync();
        }
    if (thread == 0 && count != 0) finishPixel(kPixelWords * local, p, front);
}
