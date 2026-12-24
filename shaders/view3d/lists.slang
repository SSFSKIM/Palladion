// The pixels with a list of at most eight links, from their queue: a thread a sample, eight pixels to a group. firstRow
// is the page's tickets and width the first one's place in words, as tail.slang's.
groupshared uint groupWords[8 * 20];
#ifdef VIEW_NUMBERS
#include "seen.slang"
groupshared float seenDepth[4 * 64];
groupshared uint seenId[64], seenRg[64], seenBa[64];  // a fragment's samples above its id's sixteen bits, in seenMask
groupshared uint seenMask[64];
uint foldSeen(uint start, uint count, uint s, inout Acc acc) {
    Frag a[kReg];
    uint n = 0u;
    for (uint i = 0u; i < count; ++i) {
        const uint at = start + i;
        if ((seenMask[at] >> s & 1u) == 0u) continue;
        Frag f;
        f.z = seenDepth[4u * at + s], f.id = seenId[at], f.rg = seenRg[at], f.ba = seenBa[at];
        uint pos = 0u;
        [ForceUnroll] for (uint k = 0u; k < kReg; ++k) if (k < n && inFront(a[k], f)) ++pos;
        [ForceUnroll] for (uint j = kReg - 1u; j > 0u; --j) if (j > pos && j <= n) a[j] = a[j - 1u];
        [ForceUnroll] for (uint j = 0u; j < kReg; ++j) if (j == pos) a[j] = f;
        ++n;
    }
    uint layers = 0u;
    [ForceUnroll] for (uint k = 0u; k < kReg; ++k)
        if (k < n && (k == 0u || !sameKey(a[k], a[k - 1u]))) under(acc, a[k]), ++layers;
    return layers;
}
#endif
#include "resolve_store.slang"

[shader("compute")]
[numthreads(32, 1, 1)]
void csLists(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint s = lane & 3u, local = lane >> 2, ticket = 8u * gid.x + local;
    uint pixel = 0, head = 0;  // no list: past the page, or a ticket that nobody was granted
    if (ticket < gRes.firstRow) {
        pixel = gRes.heads[gRes.width + 2u * ticket];
        head = gRes.heads[gRes.width + 2u * ticket + 1u];
    }
    const uint width = gScene.step[0].size.x;
#ifdef VIEW_NUMBERS
    const uint cell = pixel & 0xfffffffu;
    const int2 p = int2(cell % width, cell / width);
#else
    const int2 p = int2(pixel % width, pixel / width);
    const uint count = head;
#endif
    uint front = kNoDraw;
#ifdef VIEW_NUMBERS
    // The pixel's four threads make them, and then each orders them at its sample.
    // Its length is above the pixel; past the places' it goes on in the pool.
    const uint count = pixel >> 28;
#if NEAR_PLACES < 8
    if (s == 0u) {
        uint cur = head;
        for (uint i = kNear; i < count; ++i) {
            seenMask[8u * local + i] = cur != 0u ? seenFar(cur) : 0xffffffffu;  // a list that the pool refused
            if (cur != 0u) cur = seenNext(cur);
        }
    }
    GroupMemoryBarrierWithGroupSync();
#endif
    for (uint i = s; i < count; i += 4u) {
#if NEAR_PLACES < 8
        const uint place = i < kNear ? seenNear(p, i) : seenMask[8u * local + i];
        if (place == 0xffffffffu) { seenMask[8u * local + i] = 0u; continue; }
        const Seen f = seenAt(place);
#else
        const Seen f = seenAt(seenNear(p, i));
#endif
        const uint at = 8u * local + i;
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) seenDepth[4u * at + k] = sampleDepthAt(f.z, f.slope, k);
        seenId[at] = f.id, seenRg[at] = f.rg, seenBa[at] = f.ba, seenMask[at] = f.mask;
    }
    GroupMemoryBarrierWithGroupSync();
    if (count != 0u) {
        Acc acc = emptyAcc();
        const uint layers = foldSeen(8u * local, count, s, acc);
        front = finishSample(20u * local, p, s, acc, layers);
    }
#else
    if (head != 0u) {
        Acc acc = emptyAcc();
        bool cut;
        const uint layers = compositeList(head, s, acc, cut);
        if (cut) gRes.report->truncated.max(1u);
        front = finishSample(20u * local, p, s, acc, layers);
    }
#endif
    GroupMemoryBarrierWithGroupSync();
    if (count != 0u && s == 0u) finishPixel(20u * local, p, front);
}
