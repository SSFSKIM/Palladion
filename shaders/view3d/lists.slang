// The pixels with a list of at most eight links, from their queue: a thread a sample, eight pixels to a group. firstRow
// is the page's tickets and width the first one's place in words, as tail.slang's.
groupshared uint groupWords[8 * kPixelWords];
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
    const int2 p = int2(pixel % width, pixel / width);
    uint front = kNoDraw;
    if (head != 0u) {
        Acc acc = emptyAcc();
        bool cut;
        const uint layers = compositeList(head, s, acc, cut);
        if (cut) gRes.report->truncated.max(1u);
        front = finishSample(kPixelWords * local, p, s, acc, layers);
    }
    GroupMemoryBarrierWithGroupSync();
    if (head != 0u && s == 0u) finishPixel(kPixelWords * local, p, front);
}
