// The resolve with one thread a pixel, in square groups. A pixel without a list is finished here. One with a list gets a
// ticket in a queue by the list's length, and only the queues' own groups give it a thread a sample: lists.slang's for
// up to eight links, tail.slang's for more. (Four threads for every pixel spend most of their time being started: on an
// L4 a frame of eight opaque views, Classroom at 4K, takes 31.9 ms with them and 23.6 so.)
#include "resolve_pixel.slang"

static const uint kTilesPerRow = 64u;  // abi.h's
// The side in pixels of a group over a whole picture, abi.h's pixels_side. An L4 takes about 3 ns to start a group,
// whatever it does: 0.37 ms for a picture of 4K in groups of 8x8.
#ifdef VIEW_IDS
static const uint kSide = 16u;
#include "square.slang"
uint2 inGroup(uint lane) { return inSquare(lane); }
#else
static const uint kSide = 8u;
uint2 inGroup(uint lane) { return uint2(lane % 8u, lane / 8u); }
#endif

void resolvePixel(int2 p) {
    uint4 words[4];
    uint front = kNoDraw;
#ifdef VIEW_IDS
    opaqueSamples(p, words, front);
#else
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        Acc acc = emptyAcc();
        words[s] = endSample(acc, p, s);
        if (s == 0) front = acc.front;
    }
#endif
    storePixel(words, p, front);
}

#ifdef VIEW_OPAQUE_ONLY
void visit<let SIDE : uint>(int2 p, bool ours, uint lane) {
    if (ours) resolvePixel(p);
}
#else
#include "tail_route.slang"
#include "tail_enqueue.slang"
static const uint kNoTicket = 0xFFFFFFFFu;  // bumpRefused's
groupshared bool groupListed[kSide * kSide];
groupshared uint groupRows[kSide];  // the same, a row to a word
groupshared uint groupBase;

// After the heads: granted or requested counts, identical on a fit. On a node miss the requested variant classifies all
// raw requests, those of a pixel that was granted none too; indirect argument generation then suppresses all sorts. The tickets follow, and the five queues' headers
// follow samples, layers, truncated. A group asks for the tickets of its short lists at once: where they are refused the
// queue has a hole, whose tickets are the zeros it was cleared to. SIDE is the group's.
void visit<let SIDE : uint>(int2 p, bool ours, uint lane) {
#ifdef VIEW_POISON_EXTERIOR
    // Test-only half-open bounds (tests/poison.h). Exclude the pixel
    // before any list or MSAA read; no ticket can undo this write.
    const uint4 band = gScene.step[0].band;
    if (ours && (uint(p.x) < band.x || uint(p.y) < band.z ||
                 uint(p.x) >= band.w || uint(p.y) >= gScene.step[0].size.w)) {
        ours = false;
        gRes.outOW.Store(p, float4(32.0, 32.0, 32.0, 1.0));
        gRes.outS.Store(p, float4(32.0, 32.0, 32.0, 0.0));
        gRes.outEdge.Store(p, 0u);
        if (gRes.entities != nullptr) gRes.outEntity.Store(p, 0u);
        gRes.outDepth.Store(p, 0.0);
    }
#endif
    const uint width = gScene.step[0].size.x, pixels = width * gScene.step[0].size.y;
    const uint pixel = uint(p.y) * width + uint(p.x);
    const uint links = ours ? gRes.heads[pixels + pixel] : 0u;
    const uint work = tailClass(links);
    const bool listed = links != 0u && work == 0u;
#ifdef VIEW_IDS
    // Every pixel keeps its opaque samples; its list's own group reads them back and puts the list over them.
    if (ours) resolvePixel(p);
#else
    if (ours && links == 0u) resolvePixel(p);
#endif
    groupListed[lane] = listed;
    GroupMemoryBarrierWithGroupSync();
    if (lane < SIDE) {
        uint row = 0;
        [ForceUnroll] for (uint k = 0; k < SIDE; ++k) row |= (groupListed[SIDE * lane + k] ? 1u : 0u) << k;
        groupRows[lane] = row;
    }
    GroupMemoryBarrierWithGroupSync();
    uint before = 0, all = 0;
    [ForceUnroll] for (uint r = 0; r < SIDE; ++r) {
        const uint row = groupRows[r];
        before += countbits(r < lane / SIDE ? row : r == lane / SIDE ? row & ((1u << (lane % SIDE)) - 1u) : 0u);
        all += countbits(row);
    }
    BumpCounter* queues = (BumpCounter*)((uint*)gRes.report + 6);
    if (all != 0u) {
        if (lane == 0u) groupBase = bumpTakeGuarded(queues + kListQueue, 2u * all);
        GroupMemoryBarrierWithGroupSync();
    }
    if (links == 0u) return;
    uint ticket = kNoTicket;  // in words
    if (listed) {
        if (!bumpRefused(groupBase)) ticket = queueStart(queues, kListQueue) + groupBase + 2u * before;
    } else if (work == 5u) {
        gRes.report->truncated.max(1u);
    } else {
        ticket = tailTicket(queues, work - 1u);
    }
#ifndef VIEW_IDS
    // Defined placeholders, also on a condemned attempt, until the ticket's one group writes the final values.
    gRes.outOW.Store(p, float4(0));
    gRes.outS.Store(p, float4(0));
    gRes.outEdge.Store(p, 0u);
    if (gRes.entities != nullptr) gRes.outEntity.Store(p, 0u);
    gRes.outDepth.Store(p, 0.0);
#endif
    if (!bumpRefused(ticket)) putTicket(gRes.heads + max(2u * pixels, 5u * 4096u), ticket, pixel, gRes.heads[pixel]);
}
#endif

// From firstRow's origin, its columns in eights, to width's end, its rows in the high half.
[shader("compute")]
[numthreads(kSide, kSide, 1)]
void csPixels(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 p = kSide * gid.xy + inGroup(lane) + uint2(8u * (gRes.firstRow >> 16), gRes.firstRow & 0xffffu);
    visit<kSide>(int2(p), p.x < (gRes.width & 0xffffu) && p.y < gRes.width >> 16, lane);
}

// Only the tiles listed after the step's record (view.cpp's listed_tiles), kTilesPerRow to a row of groups. firstRow is
// the first one's place in the list; width is the chunk's first row and, in the high half, its end.
[shader("compute")]
[numthreads(8, 8, 1)]
void csTilePixels(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    const uint width = gScene.step[0].size.x, across = (width + 7) / 8;
    const uint tile = ((uint*)(gRes.step + 1))[gRes.firstRow + kTilesPerRow * gid.y + gid.x];
    const uint2 p = uint2(tile % across, tile / across) * 8 + at.xy;
    visit<8u>(int2(p), p.x < width && p.y >= (gRes.width & 0xffffu) && p.y < gRes.width >> 16, lane);
}

// Same chunk and cost, one dispatch, of whole rows from firstRow to width. Only small group limits need another
// iteration.
[shader("compute")]
[numthreads(kSide, kSide, 1)]
void csPixelsLimited(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint width = gScene.step[0].size.x, stride = kSide * gScene.step[0].size.z;
    for (uint y = kSide * gid.y + gRes.firstRow; y < gRes.width; y += stride)
        for (uint x = kSide * gid.x; x < width; x += stride) {
            const uint2 p = uint2(x, y) + inGroup(lane);
            visit<kSide>(int2(p), p.x < width && p.y < gRes.width, lane);
            GroupMemoryBarrierWithGroupSync();
        }
}
