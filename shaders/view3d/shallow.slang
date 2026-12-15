#include "tail_route.slang"
#include "tail_enqueue.slang"

// On replay only the tickets and sort keys live in private scratch.
uint* pixelLinks() {
#ifdef VIEW_REPLAY
    return gRes.links;
#else
    return gRes.heads;
#endif
}

// After the heads: granted or requested counts, identical on a fit.
// On a node miss the requested variant classifies all raw requests;
// indirect argument generation then suppresses all sorts.
// Tickets follow it; the four headers follow samples, layers, truncated.
// Never run the opaque end twice: it too may claim an edge record.
// A queued pixel gets defined placeholders (also on a condemned attempt)
// until its one tail group writes the final values.
bool deferred(int2 p, uint s) {
    uint pixel = uint(p.y) * gRes.width + uint(p.x);
    uint pixels = gRes.width * gScene.step[0].size.y;
    uint head = pixelLinks()[pixel];
    uint work = tailClass(pixelLinks()[pixels + pixel]);
    if (work == 0) return false;
    if (s == 0) {
        if (work == 5) gRes.report->truncated.max(1u);
        else {
            BumpCounter* queues = (BumpCounter*)((uint*)gRes.report + 6);
            tailEnqueue(queues, gRes.heads + max(2u * pixels, 5u * 4096u), work - 1, pixel, head);
        }
        gRes.outOW.Store(p, float4(0));
        gRes.outS.Store(p, float4(0));
        gRes.outEdge.Store(p, 0u);
        if (gRes.entities != nullptr) gRes.outEntity.Store(p, 0u);
        gRes.outDepth.Store(p, 0.0);
    }
    return true;
}

groupshared uint groupWords[8 * 20];
#include "resolve_store.slang"

[shader("compute")]
[numthreads(32, 1, 1)]
void csResolve(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    uint s = lane & 3u, localPixel = lane >> 2;
    int2 p = int2(gid.x * 8 + localPixel, gid.y + gRes.firstRow);
    // One ticket owner per pixel even if subgroups are partial. Every
    // thread reaches the barrier, including padding and deferred pixels.
    bool shallow = uint(p.x) < gRes.width;
    if (shallow) shallow = !deferred(p, s);
    uint front = kNoDraw;
    if (shallow) {
        Acc acc = emptyAcc();
        bool cut;
        uint layers = compositeList(pixelLinks()[uint(p.y) * gRes.width + uint(p.x)], s, acc, cut);
        if (cut) gRes.report->truncated.max(1u);
        front = finishSample(localPixel * 20, p, s, acc, layers);
    }
    GroupMemoryBarrierWithGroupSync();
    if (shallow && s == 0) finishPixel(localPixel * 20, p, front);
}
