// The resolve with one thread a pixel, in square groups. A pixel without a list is finished here. One with a list gets a
// ticket in a queue by the list's length, and only the queues' own groups give it a thread a sample: lists.slang's for
// up to eight links, tail.slang's for more. (Four threads for every pixel spend most of their time being started: on an
// L4 a frame of eight opaque views, Classroom at 4K, takes 31.9 ms with them and 23.6 so.)
#include "resolve_pixel.slang"

static const uint kTilesPerRow = 64u;  // abi.h's

#if defined(VIEW_IDS) && !defined(VIEW_OPAQUE_ONLY)
// The films' raster lies over all else that a pixel shows: where it has a list they are in that.
bool filmed() { return gRes.entities == nullptr && gRes.entity.x != 0xffffffffu; }
uint4 filmOver(uint4 words, float4 film) {
    if (film.a == 0.0) return words;
    const float through = 1.0 - film.a;
    const float4 o = float4(unpackHalf2(words.x), unpackHalf2(words.y)) * through;
    const float2 last = unpackHalf2(words.w);
    const float3 l = float3(unpackHalf2(words.z), last.x) * through + film.rgb;
    const float c = last.y > 0.0 ? through * last.y + (o.a + film.a) * lightLuminance(film.rgb) : 0.0;  // endSample's
    return uint4(packHalf2(o.r, o.g), packHalf2(o.b, o.a + film.a), packHalf2(l.r, l.g), packHalf2(l.b, c));
}
#endif

#if defined(VIEW_IDS) && (defined(VIEW_AIR) || defined(VIEW_CARDS))
// Over a pixel's words the lines, the farther of their two pictures first, and what is flat behind, between and before them. A pixel with
// a list has them among its layers (lines_over.slang). `left`: of what each sample had, what all that lets through. False where there is
// none. What is flat has one place here that asks for it: each is a kernel's worth of code, and three of them took a compiler most of an hour.
// `light`, `drawn`: the pixel's lines, of no area for none; the air before the second is gLineAir.
#ifdef VIEW_AIR
bool laidOver(int2 p, LineSpot light, LineSpot drawn, inout uint4 words[4], out float4 left) {
#else
bool laidOver(int2 p, inout uint4 words[4], out float4 left) {
#endif
    left = 1.0;
    bool some = false;
#ifdef VIEW_AIR
    const uint far = light.area > 0.0 && (drawn.area <= 0.0 || light.z <= drawn.z) ? 0u : 1u;
    [loop] for (uint k = 0; k < 3; ++k) {
        const uint which = (k ^ far) & 1u;
        LineSpot l = drawn;
        if (which == 0u) l = light;
        if (k < 2u && l.area <= 0.0) continue;
#ifdef VIEW_CARDS
        float4 those;
        flatTo = k < 2u ? l.z : 2.0;
        if (flatsOver(p, words, those)) some = true;
        left *= those, flatFrom = flatTo;
#endif
        if (k < 2u) lineOver(which, l, p, words, left), some = true;
    }
#ifdef VIEW_CARDS
    flatFrom = -1.0;  // for the next pixel of this thread
#endif
#else
    some = flatsOver(p, words, left);
#endif
    return some;
}
#endif

void resolvePixel(int2 p, bool alone = false) {
    uint4 words[4];
    uint front = kNoDraw;
#ifdef VIEW_IDS
    opaqueSamples(p, words, front);
#if defined(VIEW_AIR) || defined(VIEW_CARDS)
    float4 left;
#ifdef VIEW_AIR
    LineSpot light = (LineSpot)0, drawn = (LineSpot)0;
    if (alone && !linesLater()) light = lineAt(0u, p), drawn = lineAt(1u, p);
    wordsInAir(p, words, drawn.area > 0.0 ? drawn.away : 0.0);
    if (alone) laidOver(p, light, drawn, words, left);
#else
    if (alone) laidOver(p, words, left);
#endif
#endif
#ifndef VIEW_OPAQUE_ONLY
    if (filmed())
        [ForceUnroll] for (uint s = 0; s < 4; ++s) words[s] = filmOver(words[s], filmAt(p, int(s)));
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

#ifdef VIEW_LIT
#include "left_over.slang"
#endif
// On Metal what shades here is relaxed math (gpu/push.slang), since it ends as colour: a lit view's kernels, and those that a Mac
// shades card pictures with. The functions named hold mirrored.slang's `precise`, which is for Vulkan's kernels to agree; not
// placedAt, whose `precise` is a place. The other kernels made of this file are not a Mac's, or have to equal a fused form.
#if defined(VIEW_LIT) && defined(VIEW_AROUND)
#define SHADES_LIGHT [RelaxedMathWhere("litLight scatteringOf allRound", "")]
#elif defined(VIEW_LIT)
#define SHADES_LIGHT [RelaxedMathWhere("litLight scatteringOf", "")]
#elif defined(VIEW_CARDS) && defined(VIEW_WHOLE_LAMPS)
#define SHADES_LIGHT [RelaxedMathWhere("triangleColour wholeRadiance", "")]
#else
#define SHADES_LIGHT
#endif

#ifdef VIEW_LEFT
// The pixels that the kernels below have left, in a module of its own, for a view with lists or without.
SHADES_LIGHT [shader("compute")]
[numthreads(64, 1, 1)]
void csLeftPixels(uint3 t : SV_DispatchThreadID) {
    int2 p;
    if (leftPixel(gRes.left, t.xy, gRes.width, gRes.firstRow, p)) resolvePixel(p);
}
#else
// A kernel that asks what the air holds does every pixel itself.
#if defined(VIEW_LIT) && !defined(VIEW_AIR)
#define VIEW_LEAN
#endif
#ifdef VIEW_LEAN
// A pixel that is one surface whole, or none, under one film at most. False for another.
bool resolveWhole(int2 p) {
#ifndef VIEW_OPAQUE_ONLY
    float4 film = 0.0;
    if (filmed()) {
        film = filmAt(p, 0);
        [ForceUnroll] for (uint s = 1; s < 4; ++s)
            if (any(filmAt(p, int(s)) != film)) return false;
    }
#endif
    float4 colour;
    uint draw;
    if (!litWhole(gRes.shaded, p, gScene.step[0].background.rgb, colour, draw)) return false;
    uint4 w = sampleWords(colour);
#ifndef VIEW_OPAQUE_ONLY
    w = filmOver(w, film);
#endif
    const float4 ow = float4(unpackHalf2(w.x), unpackHalf2(w.y));
    const float3 lit = float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
    storeEnd(p, ow, lit, unpackHalf2(w.w).y, 0u, draw != 0u ? (draw - 1u) << 16 : kNoDraw, false, brightOf(ow.rgb, lit));
    return true;
}
#endif

#ifdef VIEW_OPAQUE_ONLY
void visit(int2 p, bool ours, uint lane) {
#ifdef VIEW_LEAN
    bool left = false;
    if (ours) left = !resolveWhole(p);
    fileLeft(gRes.left, p, left, lane);
#else
    if (ours) resolvePixel(p);
#endif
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
#ifdef VIEW_LEAN
    bool left = false;
    if (ours) left = !resolveWhole(p);
    fileLeft(gRes.left, p, left, lane);
#elif defined(VIEW_IDS)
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
SHADES_LIGHT [shader("compute")]
[numthreads(8, 8, 1)]
void csPixels(uint3 t : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    const uint2 p = t.xy + uint2(8u * (gRes.firstRow >> 16), gRes.firstRow & 0xffffu);
    visit(int2(p), p.x < (gRes.width & 0xffffu) && p.y < gRes.width >> 16, lane);
}

// Only the tiles listed after the step's record (view.cpp's listed_tiles), kTilesPerRow to a row of groups. firstRow is
// the first one's place in the list; width is the chunk's first row and, in the high half, its end.
SHADES_LIGHT [shader("compute")]
[numthreads(8, 8, 1)]
void csTilePixels(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    const uint width = gScene.step[0].size.x, across = (width + 7) / 8;
    const uint tile = ((uint*)(gRes.step + 1))[gRes.firstRow + kTilesPerRow * gid.y + gid.x];
    const uint2 p = uint2(tile % across, tile / across) * 8 + at.xy;
    visit(int2(p), p.x < width && p.y >= (gRes.width & 0xffffu) && p.y < gRes.width >> 16, lane);
}

#ifdef VIEW_CARDS
// Before the resolve: where a pixel has a list, its cards join it. The push block is csPixels'.
[shader("compute")]
[numthreads(8, 8, 1)]
void csJoinCards(uint3 t : SV_DispatchThreadID) {
#ifdef VIEW_CARD_ROWS
    t.y += gRes.firstRow;
    if (t.y >= gRes.width) return;
#endif
    const uint2 p = t.xy;
    const uint2 size = gScene.step[0].size.xy;
    if (any(p >= size)) return;
    const uint cells = cellCount(size), cell = cellOf(p, size.x), links = gRes.heads[cells + cell];
    if (links == 0u) return;
    const uint more = flatsJoin(int2(p), cell, links);
    if (more != 0u) gRes.heads[cells + cell] = links + more;
}
// After a resolve that knows of no cards, engine.lit3d's, and the edges cleaned: over what is stored of each pixel without a list,
// with the frame's lines, which lie before some of them and behind others (kLinesLater).
// A cleaned one has the areas of its surfaces, which show through a card as its samples do (areasBehind).
[shader("compute")]
[numthreads(8, 8, 1)]
void csCardsOver(uint3 t : SV_DispatchThreadID) {
#ifdef VIEW_CARD_ROWS
    t.y += gRes.firstRow;
    if (t.y >= gRes.width) return;
#endif
    const int2 p = int2(t.xy);
    const uint2 size = gScene.step[0].size.xy;
    if (any(t.xy >= size) || gRes.heads[cellCount(size) + cellOf(t.xy, size.x)] != 0u) return;
#ifdef VIEW_AIR
    gWalk.count = gWalk.met = 0u;  // endSample's
    LineSpot light = (LineSpot)0, drawn = (LineSpot)0;
    if (linesLater()) light = lineAt(0u, p), drawn = lineAt(1u, p);
    if (!flatsNear(p) && !(light.area > 0.0 || drawn.area > 0.0)) return;
#else
    if (!flatsNear(p)) return;
#endif
    uint4 words[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        Acc acc = emptyAcc();
        words[s] = endSample(acc, p, s);
    }
    float4 left;
#ifdef VIEW_AIR
    if (drawn.area > 0.0 && viewAir()->layers != 0u) gLineAir = airSum(viewAir(), float2(p) + 0.5, drawn.away);
    if (laidOver(p, light, drawn, words, left)) storePixel(words, p, kNoDraw, true, left);
#else
    if (laidOver(p, words, left)) storePixel(words, p, kNoDraw, true, left);
#endif
}
#endif
#endif
