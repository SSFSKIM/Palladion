// The pixels with a list of at most eight links, from their queue: a thread a sample, eight pixels to a group. firstRow
// is the page's tickets and width the first one's place in words, as tail.slang's.
groupshared uint groupWords[8 * 20];
#include "resolve_store.slang"
#ifdef VIEW_PLACES
#include "seen.slang"
groupshared float seenDepth[4 * 64];
groupshared uint seenId[64], seenRg[64], seenBa[64];
groupshared uint seenMask[64];  // a fragment's place, and then its samples
static const uint kNowhere = 0xffffffffu;
uint foldSeen(uint start, uint count, uint s, inout Acc acc) {
    Frag a[kReg];
    float near[kReg];
    uint n = 0u;
    for (uint i = 0u; i < count; ++i) {
        const uint at = start + i;
        if ((seenMask[at] >> s & 1u) == 0u) continue;
        Frag f;
        f.z = seenDepth[4u * at + s], f.id = seenId[at], f.rg = seenRg[at], f.ba = seenBa[at];
        uint pos = 0u;
        [ForceUnroll] for (uint k = 0u; k < kReg; ++k) if (k < n && inFront(a[k], f)) ++pos;
        const float touches = touchingAt(seenDepth[4u * at], seenDepth[4u * at + 1u], seenDepth[4u * at + 2u], seenDepth[4u * at + 3u]);
        [ForceUnroll] for (uint j = kReg - 1u; j > 0u; --j) if (j > pos && j <= n) a[j] = a[j - 1u], near[j] = near[j - 1u];
        [ForceUnroll] for (uint j = 0u; j < kReg; ++j) if (j == pos) a[j] = f, near[j] = touches;
        ++n;
    }
    uint layers = 0u;
    Held held;
    held.count = 0u;
    n = min(n, kReg);
    for (uint k = 0u; k <= n; ++k) {
        if (k != 0u && k != n && sameKey(a[k], a[k - 1u])) continue;
        const uint out = k == n ? held.count : leaves(held, a[k]);
        for (uint j = 0u; j < out; ++j) layerOn(acc, held.all[j]);
        if (k != n) hold(held, out, a[k], near[k]), ++layers;
    }
    return layers;
}
#endif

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
#ifdef VIEW_PLACES
    const uint count = pixel >> 28;  // pixels.slang's
    pixel &= 0xfffffffu;
#else
    const uint count = head;
#endif
    const int2 p = int2(pixel % width, pixel / width);
    uint front = kNoDraw;
#ifdef VIEW_PLACES
    // The first fragments have their places and the others follow a link; the pixel's four threads take them, and then
    // each orders them at its sample.
    if (s == 0u) {
        uint link = head;
        for (uint i = 0u; i < count; ++i) {
            uint place = seenNear(p, i);
            if (i >= kNear) {
                place = link != 0u ? seenFar(link) : kNowhere;  // refused by the pool: the frame is drawn again
                if (link != 0u) link = seenNext(link);
            }
            seenMask[8u * local + i] = place;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i = s; i < count; i += 4u) {
        const uint at = 8u * local + i, place = seenMask[at];
        seenMask[at] = 0u;
        if (place == kNowhere) continue;
        const Seen f = seenAt(place);
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) seenDepth[4u * at + k] = sampleDepthAt(f.z, f.slope, k);
        seenId[at] = f.id, seenRg[at] = f.rg, seenBa[at] = f.ba, seenMask[at] = f.mask;
    }
    GroupMemoryBarrierWithGroupSync();
    if (count != 0u) {
        Acc acc = startSample(p, s);
        const uint layers = foldSeen(8u * local, count, s, acc);
        front = finishSample(20u * local, p, s, acc, layers);
    }
#else
    if (head != 0u) {
        Acc acc = startSample(p, s);
        bool cut;
        const uint layers = compositeList(head, s, acc, cut);
        if (cut) gRes.report->truncated.max(1u);
        front = finishSample(20u * local, p, s, acc, layers);
    }
#endif
    GroupMemoryBarrierWithGroupSync();
    if (count != 0u && s == 0u) finishPixel(20u * local, p, front);
}
