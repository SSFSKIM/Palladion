#include "tail_route.slang"
#include "tail_enqueue.slang"

// After the heads: granted or requested counts, identical on a fit.
// On a node miss the requested variant classifies all raw requests;
// indirect argument generation then suppresses all sorts.
// Tickets follow it; the four headers follow samples, layers, truncated.
// Never run the opaque end twice: it too may claim an edge record.
// A queued pixel gets defined placeholders (also on a condemned attempt)
// until its one tail group writes the final values.
bool deferred(int2 p, uint s, uint width) {
    uint pixel = uint(p.y) * width + uint(p.x);
    uint pixels = width * gScene.step[0].size.y;
    uint head = gRes.heads[pixel];
    uint work = tailClass(gRes.heads[pixels + pixel]);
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

void resolveGroup(uint2 gid, uint lane, uint width) {
    uint s = lane & 3u, localPixel = lane >> 2;
    int2 p = int2(gid.x * 8 + localPixel, gid.y);
    // One ticket owner per pixel even if subgroups are partial. Every
    // thread reaches the barrier, including padding and deferred pixels.
    bool shallow = uint(p.x) < width;
#ifdef VIEW_POISON_EXTERIOR
    // Test-only half-open bounds (tests/poison.h). Exclude all four lanes
    // before any list or MSAA read; no tail ticket can undo this write.
    uint4 band = gScene.step[0].band;
    if (shallow && (uint(p.x) < band.x || uint(p.y) < band.z ||
                    uint(p.x) >= band.w || uint(p.y) >= gScene.step[0].size.w)) {
        shallow = false;
        if (s == 0) {
            gRes.outOW.Store(p, float4(32.0, 32.0, 32.0, 1.0));
            gRes.outS.Store(p, float4(32.0, 32.0, 32.0, 0.0));
            gRes.outEdge.Store(p, 0u);
            if (gRes.entities != nullptr) gRes.outEntity.Store(p, 0u);
            gRes.outDepth.Store(p, 0.0);
        }
    }
#endif
#ifndef VIEW_OPAQUE_ONLY
    if (shallow) shallow = !deferred(p, s, width);
#endif
    uint front = kNoDraw;
    if (shallow) {
        Acc acc = emptyAcc();
#ifdef VIEW_OPAQUE_ONLY
        uint layers = 0;
#else
        bool cut;
        uint layers = compositeList(gRes.heads[uint(p.y) * width + uint(p.x)], s, acc, cut);
        if (cut) gRes.report->truncated.max(1u);
#endif
        front = finishSample(localPixel * 20, p, s, acc, layers);
    }
    GroupMemoryBarrierWithGroupSync();
    if (shallow && s == 0) finishPixel(localPixel * 20, p, front);
}

[shader("compute")]
[numthreads(32, 1, 1)]
void csResolve(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    // The dispatch covers only what is needed of the view: its origin is packed as abi.h says.
    resolveGroup(gid.xy + uint2(gRes.firstRow >> 16, gRes.firstRow & 0xffffu), lane, gRes.width);
}

static const uint kTilesPerRow = 64u;  // abi.h's
// Only the tiles listed after the step's record (view.cpp's listed_tiles), a tile's eight rows in eight groups and
// kTilesPerRow tiles to a row of groups. firstRow is the first one's place in the list; width is the chunk's first row
// and, in the high half, its end.
[shader("compute")]
[numthreads(32, 1, 1)]
void csTiles(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint width = gScene.step[0].size.x, across = (width + 7) / 8;
    const uint tile = ((uint*)(gRes.step + 1))[gRes.firstRow + kTilesPerRow * gid.y + gid.x / 8];
    const uint2 group = uint2(tile % across, tile / across * 8 + gid.x % 8);
    const bool ours = group.y >= (gRes.width & 0xffffu) && group.y < gRes.width >> 16;
    resolveGroup(group, lane, ours ? width : 0);
}

#ifdef VIEW_OPAQUE_ONLY
// Vulkan's: a thread a pixel, sharing nothing, in square groups. Four threads a pixel in rows of eight pixels spend most
// of their time being started: on an L4 a frame of eight views (Classroom, 4K) takes 31.9 ms with them and 23.6 so.
void resolvePixel(int2 p) {
    uint4 words[4];
    uint front = kNoDraw;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        Acc acc = emptyAcc();
        words[s] = endSample(acc, p, s);
        if (s == 0) front = acc.front;
    }
    storePixel(words, p, front);
}

// csResolve's pixels: from firstRow's origin, its columns in eights, to width's end, its rows in the high half.
[shader("compute")]
[numthreads(8, 8, 1)]
void csPixels(uint3 t : SV_DispatchThreadID) {
    const uint2 p = t.xy + uint2(8u * (gRes.firstRow >> 16), gRes.firstRow & 0xffffu);
    if (p.x < (gRes.width & 0xffffu) && p.y < gRes.width >> 16) resolvePixel(int2(p));
}

// csTiles' tiles, a group each.
[shader("compute")]
[numthreads(8, 8, 1)]
void csTilePixels(uint3 gid : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    const uint width = gScene.step[0].size.x, across = (width + 7) / 8;
    const uint tile = ((uint*)(gRes.step + 1))[gRes.firstRow + kTilesPerRow * gid.y + gid.x];
    const uint2 p = uint2(tile % across, tile / across) * 8 + lane.xy;
    if (p.x < width && p.y >= (gRes.width & 0xffffu) && p.y < gRes.width >> 16) resolvePixel(int2(p));
}
#endif

// Same chunk and cost, one dispatch. Only small group limits need
// another iteration; keep the group-word reuse barrier off the hot path.
[shader("compute")]
[numthreads(32, 1, 1)]
void csLimited(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    uint width = gScene.step[0].size.x;
    uint stride = gScene.step[0].size.z;
    for (uint y = gid.y + gRes.firstRow; y < gRes.width; y += stride)
        for (uint x = gid.x; x < (width + 7) / 8; x += stride) {
            resolveGroup(uint2(x, y), lane, width);
            GroupMemoryBarrierWithGroupSync();
        }
}
