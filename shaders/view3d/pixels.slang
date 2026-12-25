// The resolve with one thread a pixel, in square groups. A pixel without a list is finished here. One with a list gets a
// ticket in a queue by the list's length, and only the queues' own groups give it a thread a sample: lists.slang's for
// up to eight links, tail.slang's for more. (Four threads for every pixel spend most of their time being started: on an
// L4 a frame of eight opaque views, Classroom at 4K, takes 31.9 ms with them and 23.6 so.)
#include "resolve_pixel.slang"

static const uint kTilesPerRow = 64u;  // abi.h's

void resolvePixel(int2 p, bool alone = false) {
    uint4 words[4];
    uint front = kNoDraw;
#ifdef VIEW_IDS
    opaqueSamples(p, words, front);
#ifdef VIEW_AIR
    wordsInAir(p, words);
    // The lines, the farther of their two pictures first, and what is flat behind, between and before them.
    const LineSpot light = lineAt(0u, p), drawn = lineAt(1u, p);
    const uint far = light.area > 0.0 && (drawn.area <= 0.0 || light.z <= drawn.z) ? 0u : 1u;
    [ForceUnroll] for (uint k = 0; k < 2; ++k) {
        const uint which = k ^ far;
        const LineSpot l = which == 0u ? light : drawn;
        if (l.area <= 0.0) continue;
#ifdef VIEW_CARDS
        flatTo = l.z;
        if (alone) flatsOver(p, words);
        flatFrom = l.z, flatTo = 2.0;
#endif
        lineOver(which, l, words);
    }
#endif
#ifdef VIEW_CARDS
    if (alone) flatsOver(p, words);
#endif
#ifndef VIEW_OPAQUE_ONLY
    if (gRes.entities == nullptr && gRes.entity.x != 0xffffffffu) {
        // The films lie over all else that the pixel shows: where it has a list they are in that.
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const float4 f = filmAt(p, int(s));
            if (f.a == 0.0) continue;
            const float through = 1.0 - f.a;
            const float4 o = float4(unpackHalf2(words[s].x), unpackHalf2(words[s].y)) * through;
            const float3 l = float3(unpackHalf2(words[s].z), unpackHalf2(words[s].w).x) * through + f.rgb;
            words[s] = uint4(packHalf2(o.r, o.g), packHalf2(o.b, o.a + f.a), packHalf2(l.r, l.g), packHalf2(l.b, 0.0));
        }
    }
#endif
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
void visit(int2 p, bool ours, uint lane) {
    if (ours) resolvePixel(p);
}
#else
#include "tail_route.slang"
#ifdef VIEW_PLACES
#include "fragments.slang"
#endif
#include "tail_enqueue.slang"
static const uint kNoTicket = 0xFFFFFFFFu;  // bumpRefused's
groupshared bool groupListed[64];
groupshared uint groupRows[8];  // the same, a row to a word
groupshared uint groupBase;

// After the heads: granted or requested counts, identical on a fit. On a node miss the requested variant classifies all
// raw requests, those of a pixel that was granted none too; indirect argument generation then suppresses all sorts. The tickets follow, and the five queues' headers
// follow samples, layers, truncated. A group asks for the tickets of its short lists at once: where they are refused the
// queue has a hole, whose tickets are the zeros it was cleared to.
void visit(int2 p, bool ours, uint lane) {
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
        if (gRes.entities != nullptr) ENTITY.Store(p, 0u);
    }
#endif
    const uint width = gScene.step[0].size.x, pixels = width * gScene.step[0].size.y;
    const uint pixel = uint(p.y) * width + uint(p.x);
#ifdef VIEW_PLACES
    const uint cells = cellCount(gScene.step[0].size.xy), cell = cellOf(uint2(p), width);
#else
    const uint cells = pixels, cell = pixel;
#endif
    const uint links = ours ? gRes.heads[cells + cell] : 0u;
    const uint work = tailClass(links);
    const bool listed = links != 0u && work == 0u;
#ifdef VIEW_IDS
    // Every pixel keeps its opaque samples; its list's own group reads them back and puts the list over them.
    if (ours) resolvePixel(p, links == 0u);
#else
    if (ours && links == 0u) resolvePixel(p);
#endif
    groupListed[lane] = listed;
    GroupMemoryBarrierWithGroupSync();
    if (lane < 8u) {
        uint row = 0;
        [ForceUnroll] for (uint k = 0; k < 8; ++k) row |= (groupListed[8u * lane + k] ? 1u : 0u) << k;
        groupRows[lane] = row;
    }
    GroupMemoryBarrierWithGroupSync();
    uint before = 0, all = 0;
    [ForceUnroll] for (uint r = 0; r < 8; ++r) {
        const uint row = groupRows[r];
        before += countbits(r < lane / 8u ? row : r == lane / 8u ? row & ((1u << (lane % 8u)) - 1u) : 0u);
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
    if (gRes.entities != nullptr) ENTITY.Store(p, 0u);
#endif
#ifdef VIEW_PLACES
    const uint whose = listed ? pixel | links << 28 : pixel;  // csLists reads the length above the pixel
#else
    const uint whose = pixel;
#endif
    if (!bumpRefused(ticket)) putTicket(gRes.heads + max(2u * cells, 8u * 4096u), ticket, whose, gRes.heads[cell]);
}
#endif

// From firstRow's origin, its columns in eights, to width's end, its rows in the high half.
[shader("compute")]
[numthreads(8, 8, 1)]
void csPixels(uint3 t : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    const uint2 p = t.xy + uint2(8u * (gRes.firstRow >> 16), gRes.firstRow & 0xffffu);
    visit(int2(p), p.x < (gRes.width & 0xffffu) && p.y < gRes.width >> 16, lane);
}

// Only the tiles listed after the step's record (view.cpp's listed_tiles), kTilesPerRow to a row of groups. firstRow is
// the first one's place in the list; width is the chunk's first row and, in the high half, its end.
[shader("compute")]
[numthreads(8, 8, 1)]
void csTilePixels(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    const uint width = gScene.step[0].size.x, across = (width + 7) / 8;
    const uint tile = ((uint*)(gRes.step + 1))[gRes.firstRow + kTilesPerRow * gid.y + gid.x];
    const uint2 p = uint2(tile % across, tile / across) * 8 + at.xy;
    visit(int2(p), p.x < width && p.y >= (gRes.width & 0xffffu) && p.y < gRes.width >> 16, lane);
}

// Same chunk and cost, one dispatch, of whole rows from firstRow to width. Only small group limits need another
// iteration.
[shader("compute")]
[numthreads(8, 8, 1)]
void csPixelsLimited(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    const uint width = gScene.step[0].size.x, stride = 8u * gScene.step[0].size.z;
    for (uint y = 8u * gid.y + gRes.firstRow; y < gRes.width; y += stride)
        for (uint x = 8u * gid.x; x < width; x += stride) {
            const uint2 p = uint2(x, y) + at.xy;
            visit(int2(p), p.x < width && p.y < gRes.width, lane);
            GroupMemoryBarrierWithGroupSync();
        }
}

#ifdef VIEW_AIR
#include "seen.slang"
// Puts a colour, times its opacity, into a pixel's list, unless there is no place for it.
bool joins(int2 p, uint cell, uint cells, float4 v, float z, uint draw) {
    const float alpha = max(v.a, max(v.r, max(v.g, v.b)) / 64.0);  // light that hides nothing needs some to be a colour of
    const uint opacity = packOpacity(alpha), links = gRes.heads[cells + cell];
    if (opacity == 0u) return true;
    const uint4 words = uint4(draw << 16 | opacity | 15u, asuint(z), packSlopes(z, float2(0.0)), packLight(v.rgb / alpha));
    if (links < kNear) {
        *(uint4*)(gRes.nodes + seenNear(p, links)) = words;
    } else {
        BumpCounter* pool = (BumpCounter*)(uint64_t(gRes.report) - 16ull);
        const uint base = bumpTakeGuarded(pool, 8u);
        if (bumpRefused(base)) return false;
        uint* node = seenPool() + base;
        node[0] = gRes.heads[cell];
        *(uint4*)(node + 4u) = words;
        gRes.heads[cell] = base / 8u + 1u;
    }
    gRes.heads[cells + cell] = links + 1u;
    return true;
}
// Before the resolve, and before the cards: where a pixel has a list, the lines stay under it if all of it lies before them,
// as in most pixels. Else they join it, and leave their own picture.
void joinLine(int2 p, uint cells, uint cell, uint which) {
    const LineSpot l = lineAt(which, p);
    const uint links = gRes.heads[cells + cell];
    if (l.area <= 0.0) return;
    bool under = false;
    uint link = gRes.heads[cell];
    for (uint i = 0u; i < links && !under; ++i) {
        uint place = seenNear(p, i);
        if (i >= kNear) {
            if (link == 0u) break;
            place = seenFar(link), link = seenNext(link);
        }
        under = asfloat(gRes.nodes[place + 1u]) < l.z;
    }
#ifdef VIEW_CARDS
    CardDraws* draws = cardDraws(gRes.shaded, cardPictures(gRes.shaded)[0]);
    if (!under && draws->words != 0u) {
        const FlatGround ground = FlatGround(p);
        for (FlatBits bits = FlatBits(draws, p); !under && bits.more();) {
            const Flat f = flatAt(bits.next(), p, ground);
            under = f.samples != 0u && f.z.x < l.z;
        }
    }
#endif
    if (!under) return;
    if (!joins(p, cell, cells, lineAlone(which, l), l.z, viewAir()->own)) return;  // the frame is drawn again with a pool for all of them
    ((LinesSeen*)gRes.lines)->more[which].Store(p, float4(0.0));
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csJoinLines(uint3 t : SV_DispatchThreadID) {
    const uint2 p = t.xy, size = gScene.step[0].size.xy;
    if (any(p >= size)) return;
    const uint cells = cellCount(size), cell = cellOf(p, size.x);
    if (gRes.heads[cells + cell] == 0u) return;
    joinLine(int2(p), cells, cell, 0u), joinLine(int2(p), cells, cell, 1u);
}
#endif

#ifdef VIEW_CARDS
// Before the resolve: where a pixel has a list, its cards join it. The push block is csPixels'.
[shader("compute")]
[numthreads(8, 8, 1)]
void csJoinCards(uint3 t : SV_DispatchThreadID) {
    const uint2 p = t.xy;
    const uint2 size = gScene.step[0].size.xy;
    if (any(p >= size)) return;
    const uint cells = cellCount(size), cell = cellOf(p, size.x), links = gRes.heads[cells + cell];
    if (links == 0u) return;
    const uint more = flatsJoin(int2(p), cell, links);
    if (more != 0u) gRes.heads[cells + cell] = links + more;
}
#endif
