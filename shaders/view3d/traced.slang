//! targets spirv
// All the light of a view, by paths from the eye, each followed until it ends by chance (cpp/render/traced/traced.h says what goes in
// and comes out): the samples that a node adds to the sum that engine.light_sum holds, at the places that traced_sums.slang chose.
//
// A sample stands for a quarter of a pixel and a moment of the shutter, and is followed as traced_walk.slang says.
//
// A thread has one pixel and follows its samples one after another: as one path ends, the next begins, and the threads beside it
// need not wait for the longest path of each sample.
//
// ASKS: some surfaces wear an author's shader, whose code only its own kernel has. A thread's paths go on until one meets such a surface.
// Then all that it was at is kept in its slot and it asks (asked.slang); the next wave of threads takes up those that asked. So a frame's
// paths are followed in waves, of which a node has a fixed number: in the last one such a surface is of its look's plain colour. The slots are as many
// as a round of places has pixels, and a node has as many rounds as it needs for its list.
#include "view3d/traced_walk.slang"
#include "view3d/traced_state.slang"

struct Traced {            // with all of Followed (traced_walk.slang) in it
    TracedFrame* frame;
    Shaded* shaded;
    Quarters* light;
    [MayBeNull] Quarters* shown;  // with `has` & 4
    float* squares;        // of each pixel's samples' brightness, summed
    More* more;            // the samples there are to follow
    float* pieces;         // what is summed in pieces
    Work* work;
    Things seen;           // all that a view shows of surfaces, in either way
    Things casters, veils; // what throws a lamp's shadow, opaque and not
    [MayBeNull] uint64_t* rows;        // where the values are that copies have of their own look (met.slang, OwnLook)
    Heard* heard;          // what the paths are told, for the next node's
    [MayBeNull] Cell* cells;           // what those before were; null: there were none
    uint dispatch;         // which of kDispatches; ASKS: the round
    uint wave;             // ASKS: kResumes, kAsksNoMore, and the turn that it asks in
#ifdef ASKS
    Asks* asks;
#endif
};
[[vk::push_constant]] ConstantBuffer<Traced> g;

#ifdef ASKS
// A thread that waits for an answer.
struct Waits {
    Walk walk;
    Hit hit;
    uint at, index, n;     // whose samples it follows: the list's entry, the pixel's place in it and the sample
    uint pad;
};
struct Kept { uint4 words[20]; };  // as many as traced.cpp's kWaits: a float3 that begins inside of 16 bytes can't lie in memory as it is
static const uint kWaits = 80u;
Kept* keptAt(uint slot) { return (Kept*)((uint*)g.asks + (g.asks->own + kWaits * slot)); }
static const uint kAskersAcross = 128u;  // traced.cpp's

[shader("compute")]
[numthreads(8, 8, 1)]
void csPaths(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex) {
    if (sizeof(Waits) > 4u * kWaits) return;  // and no picture comes of it
    Waits o;
    uint slot = 64u * (group.y * kGroupsAcross + group.x) + index;
    const bool resumes = (g.wave & kResumes) != 0u;
    if (resumes) {
        const uint turn = (g.wave & kTurn) ^ 1u, i = 64u * (group.y * kAskersAcross + group.x) + index;
        if (i >= min(g.asks->counts[turn][g.asks->codes].load(), g.asks->slots)) return;
        slot = listOf(g.asks, turn, g.asks->codes)[i];
        o = reinterpret<Waits>(*keptAt(slot));
    } else {
        o.at = kRoundOf * g.dispatch + slot / 64u, o.index = index;
        if (o.at >= g.work->count || slot >= g.asks->slots) return;
        o.n = g.more[o.at].first;
    }
    const uint2 size = uint2(g.frame->moment[0].camera.width, g.frame->moment[0].camera.height);
    const More more = g.more[o.at];
    const uint across = (size.x + 7u) / 8u;
    const uint2 p = uint2(more.place % across, more.place / across) * 8u + uint2(o.index % 8u, o.index / 8u);
    if (any(p >= size)) return;
    const uint here = p.y * size.x + p.x, piece = (more.piece - 1u) * 64u + o.index, last = more.first + more.count;
    const bool both = (g.frame->has & 4u) != 0u;
    if (!resumes) {
        if (o.n == last) return;
        if (more.piece != 0u) {
            pieceLight(g.pieces)[piece] = {}, g.pieces[piece] = 0.0;
            if (both) pieceShown(g.pieces)[piece] = {};
        }
        o.walk = begun(p, o.n);
    }
    uint does = resumes ? answered(o.walk, o.hit, answerOf(g.asks, slot)) : kGoesOn;
    for (;;) {
        if (o.walk.asking.lamp != 0u) {
            if (does == kEnds) o.walk.asking.does |= kOver;
            does = asksOn(o.walk, o.hit);
        } else if (does == kGoesOn) {
            does = follow(o.walk, o.hit);
            if (o.walk.asking.lamp != 0u) continue;
        }
        if (does == kGoesOn) continue;
        if (does == kAsks) {
            *keptAt(slot) = reinterpret<Kept>(o);
            ask(g.asks, g.wave & kTurn, slot, askedLook(g.asks, o.hit.draw), o.hit, o.walk.from, seenBy(o.walk, o.hit));
            return;
        }
        const float3 got = ended(o.walk, o.n);
        const float4 light = float4(got, o.walk.found.lit ? 1.0 : 0.0), shown = float4(o.walk.found.shown, 0.0);
        const float bright = brightness(got, o.walk.found.shown);
        const uint q = o.n & 3u;
        if (more.piece == 0u) {
            g.light[here].of[q] += light, g.squares[here] += bright * bright;
            if (both) g.shown[here].of[q] += shown;
        } else {
            pieceLight(g.pieces)[piece].of[q] += light, g.pieces[piece] += bright * bright;
            if (both) pieceShown(g.pieces)[piece].of[q] += shown;
        }
        if (++o.n == last) return;
        o.walk = begun(p, o.n), does = kGoesOn;
    }
}
#else
[shader("compute")]
[numthreads(8, 8, 1)]
void csPaths(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID, uint index : SV_GroupIndex) {
    // The groups of all dispatches in a row are the list in its order.
    const uint all = g.work->count, at = all / kDispatches * g.dispatch + min(g.dispatch, all % kDispatches) + group.y * kGroupsAcross + group.x;
    if (at >= all / kDispatches * (g.dispatch + 1u) + min(g.dispatch + 1u, all % kDispatches)) return;
    const uint2 size = uint2(g.frame->moment[0].camera.width, g.frame->moment[0].camera.height);
    const More more = g.more[at];
    const uint across = (size.x + 7u) / 8u;
    const uint2 p = uint2(more.place % across, more.place / across) * 8u + local.xy;
    if (any(p >= size)) return;

    const uint here = p.y * size.x + p.x;
    const bool both = (g.frame->has & 4u) != 0u;
    // The sum of these alone first, so that a long one loses nothing of them.
    Quarters light = {}, shown = {};
    float squares = 0.0;
    const uint last = more.first + more.count;
    uint n = more.first;
    if (n == last) return;
    Walk w = begun(p, n);
    Hit h;
    for (;;) {
        if (follow(w, h) == kGoesOn) continue;
        const float3 got = ended(w, n);
        // An array that a number indexes would lie in the slowest memory an L4 has.
        [ForceUnroll] for (uint q = 0u; q < 4u; ++q)
            if (q == (n & 3u)) light.of[q] += float4(got, w.found.lit ? 1.0 : 0.0), shown.of[q] += float4(w.found.shown, 0.0);
        const float bright = brightness(got, w.found.shown);
        squares += bright * bright;
        ++n;
        if (more.piece == 0u && ((n - more.first) % kPiece == 0u || n == last)) {
            [ForceUnroll] for (uint q = 0u; q < 4u; ++q) {
                g.light[here].of[q] += light.of[q], light.of[q] = 0.0;
                if (both) g.shown[here].of[q] += shown.of[q];
                shown.of[q] = 0.0;
            }
            g.squares[here] += squares, squares = 0.0;
        }
        if (n == last) break;
        w = begun(p, n);
    }
    if (more.piece == 0u) return;
    const uint to = (more.piece - 1u) * 64u + index;
    pieceLight(g.pieces)[to] = light, g.pieces[to] = squares;
    if (both) pieceShown(g.pieces)[to] = shown;
}
#endif
