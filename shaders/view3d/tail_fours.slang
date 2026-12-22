#define VIEW_RESOLVE
#include "tier1_list.slang"
// Lists of nine to 32 links, four pixels to a group and eight threads to each. Walking a list is one load after another,
// so a group spends most of its time waiting, and four lists wait together. The four samples of a pixel nearly always see
// its fragments in one order: they are sorted once, by sample 0, and a sample is sorted again only where a neighbour in
// that order is out of place for it. inFront is a total order, so the sequence is the one that a sort of its own gives.
//
// firstRow is the page's tickets and width the first one's place in words. The true width lives in step.
static const uint kLinks = 32, kPixels = 4, kThreads = 8;
groupshared uint groupWords[20 * kPixels];           // resolve_store.slang's
groupshared uint groupNode[kLinks * kPixels];        // the walk's nodes; then a fragment's coverage
groupshared uint groupDepth[4 * kLinks * kPixels];   // a fragment's depth at each sample
groupshared uint groupId[kLinks * kPixels], groupRg[kLinks * kPixels], groupBa[kLinks * kPixels];
groupshared uint groupOrder[kLinks * kPixels];       // from the front: one more than a fragment's place, 0 past the end
groupshared uint groupCount[kPixels];
groupshared uint groupWrong[32];                     // a thread's samples that the order is wrong for
#include "resolve_pixel.slang"
#include "resolve_store.slang"

Frag fragment(uint at, uint s) {
    Frag f;
    f.z = asfloat(groupDepth[4 * at + s]);
    f.id = groupId[at];
    f.rg = groupRg[at];
    f.ba = groupBa[at];
    return f;
}

// One compare-exchange of a bitonic network over a pixel's order, for sample s. Insert a zero bit at `step` in the pair's
// number: no two threads touch the same place.
void exchange(uint start, uint pair, uint span, uint step, uint s) {
    uint i = 2 * pair - (pair & (step - 1)), j = i + step;
    if ((i & span) != 0) { const uint t = i; i = j; j = t; }
    const uint a = groupOrder[start + i], b = groupOrder[start + j];
    if (b == 0 || (a != 0 && !inFront(fragment(start + b - 1, s), fragment(start + a - 1, s)))) return;
    groupOrder[start + i] = b;
    groupOrder[start + j] = a;
}

void sort(uint start, uint thread, uint extent, uint s, bool ours) {
    for (uint span = 2; span <= extent; span *= 2)
        for (uint step = span / 2; step != 0; step /= 2) {
            if (ours) for (uint pair = thread; pair < extent / 2; pair += kThreads) exchange(start, pair, span, step, s);
            GroupMemoryBarrierWithGroupSync();
        }
}

// Coincident fragments of one key count once: the first of them, whose colour words are the largest.
uint fold(uint start, uint count, uint s, inout Acc acc) {
    uint layers = 0;
    Frag last;
    last.z = 2.0; last.id = last.rg = last.ba = 0;
    for (uint i = 0; i < count; ++i) {
        const uint at = start + groupOrder[start + i] - 1;
        if ((groupNode[at] & (1u << s)) == 0) continue;
        const Frag f = fragment(at, s);
        if (sameKey(last, f)) continue;
        under(acc, f);
        ++layers;
        last = f;
    }
    return layers;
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
    }
    GroupMemoryBarrierWithGroupSync();
    const uint count = groupCount[local];
    uint most = 1;
    [ForceUnroll] for (uint k = 0; k < kPixels; ++k) most = max(most, groupCount[k]);
    uint extent = 1;
    while (extent < most) extent *= 2;
    for (uint i = thread; i < extent; i += kThreads) {
        const uint at = start + i;
        if (i < count) {
            const uint b = 8 * (groupNode[at] - 1);
            const float z = asfloat(gRes.nodes[b + 1]);
            const float2 slope = float2(asfloat(gRes.nodes[b + 2]), asfloat(gRes.nodes[b + 3]));
            [ForceUnroll] for (uint s = 0; s < 4; ++s) groupDepth[4 * at + s] = asuint(sampleDepthAt(z, slope, s));
            groupId[at] = gRes.nodes[b + 4];
            groupRg[at] = gRes.nodes[b + 5];
            groupBa[at] = gRes.nodes[b + 6];
            groupNode[at] = gRes.nodes[b + 7];
        }
        groupOrder[at] = i < count ? i + 1 : 0;
    }
    GroupMemoryBarrierWithGroupSync();
    sort(start, thread, extent, 0, true);

    uint wrong = 0;
    for (uint i = thread; i + 1 < count; i += kThreads) {
        const uint a = start + groupOrder[start + i] - 1, b = start + groupOrder[start + i + 1] - 1;
        [ForceUnroll] for (uint s = 1; s < 4; ++s) if (inFront(fragment(b, s), fragment(a, s))) wrong |= 1u << s;
    }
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
        Acc acc = emptyAcc();
        const uint layers = fold(start, count, thread, acc);
        front = finishSample(20 * local, p, thread, acc, layers);
    }
    GroupMemoryBarrierWithGroupSync();
    if (any != 0)
        for (uint s = 1; s < 4; ++s) {
            if ((any >> s & 1u) == 0) continue;
            const bool again = (mine >> s & 1u) != 0;
            sort(start, thread, extent, s, again);
            if (again && folds && thread == s) {
                Acc acc = emptyAcc();
                const uint layers = fold(start, count, s, acc);
                front = finishSample(20 * local, p, s, acc, layers);
            }
            GroupMemoryBarrierWithGroupSync();
        }
    if (thread == 0 && count != 0) finishPixel(20 * local, p, front);
}
