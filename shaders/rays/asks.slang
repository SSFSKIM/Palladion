// Rays that go through surfaces whose shader says how much of them is there: a kernel can't ask that itself, so it runs twice
// round the kernels that can (cpp/render/opacity/rounds.h). The first time it writes what each ray goes through on the
// shaders' lists and what the rest takes of the ray to a word, to which those kernels add; the second time it reads the words
// where it asked, and else follows its rays as any other kernel does. It writes nothing else the first time.
//
// A kernel with SHADED includes this, sets `sAsks` once and says before each ray which it is (asking). A ray's words are
// found by its asker, a number below RayAsks::keys that one thread alone has, and by its own among the asker's; an asker has none
// before one of its rays meets such a surface, and then room for all of them.
#pragma once
#include "ray_asks.slang"

static RayAsks* sAsks;
static uint sAsker, sPart, sParts, sRay, sRays, sScene;
static bool sWaits;  // while it writes: a ray of the asker's has gone through such a surface, so nothing is known of it yet

// Its rays are of `parts` parts, each with words of its own once a ray of it needs them; `ray` counts within one, which has at most
// `rays`, the same each time. The same names of the same ray both times. `sScene`: which of RayAsks::instances.
void asking(uint asker, uint part, uint parts, uint ray, uint rays) { sAsker = asker, sPart = part, sParts = parts, sRay = ray, sRays = rays; }
bool writesAsks() { return sAsks->phase == kAsksWrite; }

// So many words more, or 0.
uint moreWords(uint many) {
    uint at;
    InterlockedAdd(sAsks->words[0], many, at);
    at += kAsksHead + sAsks->keys;
    return at + many > sAsks->room ? 0u : at;  // cpp/render/opacity/rounds.cpp's judge sees it by the count
}
// Where the ray's two words are: what it loses, and how far off the last thing lies that it met, or that it wasn't asked. 0: nowhere.
// Where the room ends an asker's words are counted all the same, each once, so that the frame drawn again has room for all.
uint wordsOfRay(bool make) {
    if (sAsker >= sAsks->keys || sRay >= sRays) return 0u;
    uint named = kAsksHead + sAsker, at = sAsks->words[named];
    if (sParts > 1u) {
        if (at == 0u) {
            if (!make) return 0u;
            at = moreWords(sParts);
            if (at == 0u) at = kNoRoom;
            else for (uint k = 0u; k < sParts; ++k) sAsks->words[at + k] = 0u;
            sAsks->words[named] = at;
        }
        if ((at & kNoRoom) != 0u) {
            const uint part = 1u << min(sPart, 30u);
            if (make && (at & part) == 0u) sAsks->words[named] = at | part, moreWords(2u * sRays);
            return 0u;
        }
        named = at + sPart, at = sAsks->words[named];
    }
    if (at == 0u) {
        if (!make) return 0u;
        at = moreWords(2u * sRays);
        if (at == 0u) at = kNoRoom;
        else for (uint k = 0u; k < sRays; ++k) sAsks->words[at + 2u * k] = 0u, sAsks->words[at + 2u * k + 1u] = kNotAsked;
        sAsks->words[named] = at;
    }
    return at == kNoRoom ? 0u : at + 2u * sRay;
}

// What a ray has met so far while it writes.
struct Asking {
    uint words;  // wordsOfRay's, once it met such a surface
    bool some;
};
// Whether the draw of a hit that is offered is one that its shader speaks for; then it is written down.
extension<let F : RAY_FLAG> RayQuery<F> {
    [ForceInline] bool candidateAsked(inout Asking a, uint64_t base, uint word, float wide, float3 way, uint moment) {
        const uint asked = asksOpacity(sAsks->lists, candidateDraw());
        if (asked == 0u) return false;
        if (isCut(base, word, CandidateObjectRayOrigin() + CandidateTriangleRayT() * CandidateObjectRayDirection())) return true;
        if (!a.some) a.some = true, a.words = wordsOfRay(true);
        OpacityAsk e;  // without words of its ray it is written all the same, or the frame drawn again would learn late how many there are
        e.word = a.words != 0u ? a.words : kAsksNobody, e.triangle = CandidatePrimitiveIndex(), e.corner = CandidateTriangleBarycentrics();
        e.instance = sAsks->instances[sScene] + CandidateInstanceIndex(), e.look = 0u, e.wide = wide, e.way = way, e.moment = moment;
        askOpacity(sAsks->lists, asked, e);
        return true;
    }
}
// The end of a ray that writes: what else takes of it.
void askedAll(Asking a, uint took, float last) {
    if (!a.some) return;
    sWaits = true;
    if (a.words == 0u) return;
    sAsks->words[a.words] = took, sAsks->words[a.words + 1u] = asuint(last);
}
// While it reads: what the ray loses, and how far off that lay. False: it was not asked, so it met no such surface.
bool wasAsked(out uint took, out float last) {
    took = 0u, last = 0.0;
    const uint at = wordsOfRay(false);
    if (at == 0u || sAsks->words[at + 1u] == kNotAsked) return false;
    took = min(sAsks->words[at], kTakesAll), last = asfloat(sAsks->words[at + 1u]);
    return true;
}
