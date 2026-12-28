// What a pixel of a stored view keeps, from its four samples' words. Every resolve ends here: pixels.slang's one thread a
// pixel, a list's four, and a long list's group.
#pragma once
#if !defined(VIEW_GLASS) || defined(VIEW_GIVEN)
#include "palladion/tile_light.slang"
// The most that one of a pixel's samples can show, or its light as one: the word of its tile has no less.
float brightOf(uint4 words[4], float3 shown, float3 lit) {
    float bright = brightOf(shown, lit);
    [ForceUnroll] for (uint s = 0; s < 4; ++s)
        bright = max(bright, brightOf(float3(unpackHalf2(words[s].x), unpackHalf2(words[s].y).x), float3(unpackHalf2(words[s].z), unpackHalf2(words[s].w).x)));
    return bright;
}
#endif
#ifdef VIEW_GLASS
#include "glass_pixel.slang"
#else
#ifdef VIEW_IDS
#ifdef VIEW_LIT
#include "lit.slang"
#endif
uint4 sampleWords(float4 colour) {
    const bool lit = colour.a > 0.5;
    const float3 o = lit ? float3(0) : colour.rgb, l = lit ? colour.rgb : float3(0);
    return uint4(packHalf2(o.r, o.g), packHalf2(o.b, colour.a), packHalf2(l.r, l.g), packHalf2(l.b, 0.0));
}
// The words of a pixel's opaque samples, shaded: what every pixel stores before any list of it is folded.
void opaqueSamples(int2 p, out uint4 words[4], out uint front) {
    float4 c[4];
#ifdef VIEW_LIT
    uint draw;
    litSamples(gRes.shaded, p, gScene.step[0].background.rgb, c, draw);
    front = draw != 0u ? (draw - 1u) << 16 : kNoDraw;
#else
    uint id[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = loadMS(gRes.opaqueDraw, p, int(s));
    sampleColours(id, p, gScene.step[0].background.rgb, c);
    front = id[0] != 0u ? drawOf(gRes.shaded, id[0]) << 16 : kNoDraw;
#endif
    [ForceUnroll] for (uint s = 0; s < 4; ++s) words[s] = sampleWords(c[s]);
}
#ifdef VIEW_AIR
#include "air.slang"
AirHead* viewAir() { return (AirHead*)(gScene.step + 1); }
BodyAt* viewBodies() { return (BodyAt*)((uint64_t*)(gRes.shaded + 1) + viewAir()->bodies); }
// A pixel's opaque samples, or the background's, seen through the air. Every kernel that shades has them in halves.
static AirSum gLineAir;  // what lies before the line that is shown (lines_over.slang), where the pixel has one: asked with its samples
uint4 shownWords(float3 c) { return uint4(packHalf2(c.r, c.g), packHalf2(c.b, 0.0), 0u, 0u); }
struct WordsInAir : AirSamples {
    uint4 words[4];
    [mutating] void seen(uint those, AirSum sum) {
        if (those == 16u) {
            gLineAir = sum;
            return;
        }
        AirHead* air = viewAir();
        uint lit = 0u;
        [ForceUnroll] for (uint i = 0; i < 4; ++i) lit |= uint(unpackHalf2(words[i].y).y > 0.5) << i;
        // The light goes to the composite as light, with the cover at which it was sent, and is developed there. Only where
        // light that is itself shown lies over it, as a screen does over a picture, is it developed here.
        if (all(sum.hides == 1.0)) {
            const float3 sent = sum.light + sum.adds;
            const float sentC = sum.open * lightLuminance(sent);
            [ForceUnroll] for (uint i = 0; i < 4; ++i) {
                if ((those >> i & 1u) == 0u) continue;
                const uint4 w = words[i];
                float3 o = sum.plain, l = sent;
                float cover = sum.weight, c = sentC;
                if ((lit >> i & 1u) == 0u) o += sum.left * float3(unpackHalf2(w.x), unpackHalf2(w.y).x);
                else {
                    const float3 own = sum.left * float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
                    l += own, cover += sum.left, c += cover * lightLuminance(own);
                }
                words[i] = uint4(packHalf2(o.r, o.g), packHalf2(o.b, cover), packHalf2(l.r, l.g), packHalf2(l.b, c));
            }
            return;
        }
        const bool mixes = airMixes(sum);
        const Air a = airOver(sum);
        uint left = those;  // the samples whose colour is as it is shown, in the end
        [ForceUnroll] for (uint i = 0; i < 4; ++i) {
            if (((those & lit) >> i & 1u) == 0u || mixes) continue;
            const float3 r = a.left * float3(unpackHalf2(words[i].z), unpackHalf2(words[i].w).x) + a.light;
            words[i] = uint4(packHalf2(a.shown.r, a.shown.g), packHalf2(a.shown.b, a.leftWeight + a.weight), packHalf2(r.r, r.g), packHalf2(r.b, 0.0));
            left &= ~(1u << i);
        }
        // How light and shown light meet is long: it is asked once for all samples without light of their own, and once for each light
        // that some of the others have, which most often is one.
        [loop] while (left != 0u) {
            const uint first = firstbitlow(left);
            uint4 w = words[0];
            [ForceUnroll] for (uint i = 1; i < 4; ++i) w = i == first ? words[i] : w;
            const bool own = (lit >> first & 1u) != 0u;
            const AirMeets meets = airMeetsOver(air, sum, own ? float3(unpackHalf2(w.z), unpackHalf2(w.w).x) : float3(0), own);
            [ForceUnroll] for (uint i = 0; i < 4; ++i) {
                if ((left >> i & 1u) == 0u || (own ? any(words[i] != w) : (lit >> i & 1u) != 0u)) continue;
                const float3 behind = own ? sum.plain : sum.left * float3(unpackHalf2(words[i].x), unpackHalf2(words[i].y).x) + sum.plain;
                words[i] = shownWords(1.0 - (1.0 - meets.over(behind)) * sum.hides);
                left &= ~(1u << i);
            }
        }
    }
};
// In a view that is looked up for a frame whose shutter is open the light stays as it leaves things (AirHead::bare), and the pixel keeps how near they are for
// whoever lays the air over it then: one over each sample's distance, 0 where there is nothing.
static bool gBare = false;
static float4 gNear = float4(0);
void wordsInAir(int2 p, inout uint4 words[4], float line = 0.0) {
    AirHead* air = viewAir();
#ifdef VIEW_LIT
    if (air->bare != 0u) {
        gBare = true;
        [ForceUnroll] for (uint i = 0; i < 4; ++i) gNear[i] = litAlong[i] > 0.0 ? 1.0 / litAlong[i] : 0.0;
        return;
    }
#endif
    if (air->layers == 0u) return;
    float4 s;
    [ForceUnroll] for (uint i = 0; i < 4; ++i)
#ifdef VIEW_LIT
        s[i] = litAlong[i] > 0.0 ? litAlong[i] : airDistance(air, 0.0);
#else
        s[i] = airDistance(air, loadMS(gRes.opaqueDepth, p, int(i)));
#endif
    WordsInAir those = {words};
    samplesInAir(air, float2(p) + 0.5, s, those, line);
    words = those.words;
}
#endif
#include "its_own.slang"
#ifdef VIEW_AIR
#include "lines_over.slang"
#endif
#ifdef VIEW_CARDS
#include "flat_walk.slang"
#endif
#include "area_record.slang"
#define VIEW_AREAS  // whose pixels may be stored by area
uint4* recordAt(uint edge) { return (uint4*)(gRes.store + 16u * ((edge & ~kByArea) - 1u)); }
// A stack over what a sample has: (O, W), and its light with root I4's C, 0 where it keeps none. What is shown before the light
// takes from its cover, and what is lit does not.
uint4 stackOver(inout Acc acc, float4 ow, float3 light, float sent) {
    const float own = lightLuminance(acc.S), open = acc.T + acc.W;
    acc.O += acc.T * ow.rgb;
    acc.W += acc.T * ow.w;
    if (open < 1.0) overItsOwn(light, sent, ow, float4(acc.O, acc.W));
    acc.S += acc.T * light;
    const float c = sent > 0.0 ? acc.W * own + open * acc.T * sent : 0.0;
    return uint4(packHalf2(acc.O.r, acc.O.g), packHalf2(acc.O.b, acc.W), packHalf2(acc.S.r, acc.S.g), packHalf2(acc.S.b, c));
}
// A sample's stack ended by what the pixel has stored: its opaque surface or the background, as endStack ends it. For s = 4 what no sample
// sees of a pixel by area. The front stays unnamed where no layer is: its entity is stored already.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    const uint edge = gRes.outEdge.Load(p);
    float4 ow, l;
    if (edge != 0u) {
        uint* w = gRes.store + 16u * ((edge & ~kByArea) - 1u) + 4u * s;
        ow = float4(unpackHalf2(w[0]), unpackHalf2(w[1]));
        l = float4(unpackHalf2(w[2]), unpackHalf2(w[3]));
    } else {
        ow = gRes.outOW.Load(p);
        l = gRes.outS.Load(p);
    }
    const float sent = edge != 0u ? l.a : max(-l.a, 0.0);
#ifdef VIEW_AIR
    walkTo(acc, -1.0);
    float shown = 0.0;
    if (gWalk.count != 0u) {
        uint4 w = stackOver(acc, ow, l.rgb, sent);
        [ForceUnroll] for (uint k = 0; k < 2; ++k)
            if (k < gWalk.count && gWalk.which[k] == 1u) shown = gWalk.line[k].away;
        if (shown > 0.0 && viewAir()->layers != 0u) gLineAir = airSum(viewAir(), float2(p) + 0.5, shown);
        for (int i = int(gWalk.count) - 1; i >= 0; --i) {
            lineOn(gWalk.which[i], gWalk.line[i], w);
            Acc over = gWalk.over[i];
            acc.T *= over.T * (1.0 - gWalk.line[i].cover);  // of what the sample had, all that lies over it
            if (over.T == 1.0 && all(over.O == 0.0) && all(over.S == 0.0)) continue;
            const float2 last = unpackHalf2(w.w);
            w = stackOver(over, float4(unpackHalf2(w.x), unpackHalf2(w.y)), float3(unpackHalf2(w.z), last.x), last.y);
        }
        return w;
    }
#endif
    return stackOver(acc, ow, l.rgb, sent);
}
#else
// A sample's stack ended by its opaque surface or the background.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    uint od = loadMS(gRes.opaqueDraw, p, int(s));
    float4 oc = od != 0u ? loadMS(gRes.opaqueColor, p, int(s)) : float4(0);
    return endStack(acc, od, oc.rgb, oc.a > 0.5, gScene.step[0].background.rgb);
}
#endif

// `bright`: brightOf of all that the pixel keeps.
void storeEnd(int2 p, float4 ow, float3 sm, float sent, uint edge, uint front, bool again, float bright) {
    raiseLight(gRes.store, uint2(p), gScene.step[0].size.x, bright);
    gRes.outOW.Store(p, ow);
    // Beside the light its C, less, where there is one. No frame of engine.shutter has such a pixel, and a view of light
    // alone has the coverage for that there (regions/shutter.slang).
#ifdef VIEW_LIT
    gRes.outS.Store(p, float4(sm, sent > 0.0 ? -sent : ow.w));
#else
    gRes.outS.Store(p, float4(sm, -sent));
#endif
    gRes.outEdge.Store(p, edge);
    if (gRes.entities != nullptr && !(again && front == kNoDraw))
        ENTITY.Store(p, front != kNoDraw ? gRes.entities[entitySlot(front)] : 0u);
}

#ifdef VIEW_AREAS
// The same of a pixel by area, whose lights end as these (edges_pixel.slang has stored it, and what it shows beside its mean light is
// no longer so).
void storeAreas(uint4 words[4], uint4 fifth, uint edge, int2 p, uint front) {
    uint4* record = recordAt(edge);
    const AreaShares its = areaShares(record);
    float4 ow = float4(0);
    float3 sm = float3(0);
    float sent = 0.0, all = 0.0;
    uint4 first = uint4(0);
    bool differ = false;
    float bright = 0.0;
    [ForceUnroll] for (uint k = 0; k < 5; ++k) {
        uint4 w = fifth;
        float share = its.fifth;
        if (k < 4u) w = words[min(k, 3u)], share = its.own[min(k, 3u)];
        if (!(share > 0.0)) continue;
        if (all == 0.0) first = w;
        differ = differ || any(w != first);
        bright = max(bright, brightOf(float3(unpackHalf2(w.x), unpackHalf2(w.y).x), float3(unpackHalf2(w.z), unpackHalf2(w.w).x)));
        const float2 last = unpackHalf2(w.w);
        ow += share * float4(unpackHalf2(w.x), unpackHalf2(w.y)), sm += share * float3(unpackHalf2(w.z), last.x), sent += share * last.y;
        all += share;
    }
    if (differ) {
        [ForceUnroll] for (uint k = 0; k < 4; ++k) record[k] = words[k];
        record[kAreaFifth] = fifth;
        record[kAreaGap].w &= ~kHasGap;
        ow = roundHalf4(ow / all), sm = roundHalf3(sm / all), sent /= all;
    } else {
        const float2 last = unpackHalf2(first.w);
        ow = float4(unpackHalf2(first.x), unpackHalf2(first.y)), sm = float3(unpackHalf2(first.z), last.x), sent = last.y;
    }
    storeEnd(p, ow, sm, sent, differ ? edge : 0u, front, true, bright);
}
#endif

// The products of a pixel whose four samples end as `words`; `again` where it has stored its opaque samples before.
void storePixel(uint4 words[4], int2 p, uint front, bool again = false) {
    float4 ow;
    float3 sm;
    bool differ;
    combineSamples(words[0], words[1], words[2], words[3], ow, sm, differ);
#if defined(VIEW_IDS) && defined(VIEW_AIR) && defined(VIEW_LIT)
    // Two things of one colour are two all the same where the air between them is laid over them later.
    if (gBare) {
        const float2 ends = float2(max(max(gNear.x, gNear.y), max(gNear.z, gNear.w)), min(min(gNear.x, gNear.y), min(gNear.z, gNear.w)));
        differ = differ || ends.x - ends.y > 0.05 * ends.x;
    }
#endif
    uint edge = 0;
    float bright = brightOf(ow.rgb, sm);
    if (differ) {
        bright = max(bright, brightOf(words, ow.rgb, sm));
        uint base = 0;
#ifdef VIEW_IDS
        // Its own record again, if it has one.
        if (again) edge = gRes.outEdge.Load(p);
        if (edge != 0u) base = 16u * (edge - 1u);
        else
#endif
            base = bumpTakeGuarded((BumpCounter*)gRes.report, 16u);
        if (!bumpRefused(base)) {
            [ForceUnroll] for (uint s = 0; s < 4; ++s)
                [ForceUnroll] for (uint k = 0; k < 4; ++k) gRes.store[base + 4 * s + k] = words[s][k];
            edge = base / 16 + 1;
        }
    }
#if defined(VIEW_IDS) && defined(VIEW_AIR) && defined(VIEW_LIT)
    if (gBare) {
        if (edge != 0u)
            [ForceUnroll] for (uint s = 0; s < 4; ++s) gRes.store[16u * (edge - 1u) + 4u * s + 3u] = (words[s].w & 0xffffu) | packHalf2(gNear[s], 0.0) << 16u;
        gRes.outOW.Store(p, ow);
        gRes.outS.Store(p, float4(sm, dot(gNear, float4(0.25))));
        gRes.outEdge.Store(p, edge);
        raiseLight(gRes.store, uint2(p), gScene.step[0].size.x, bright);
        if (gRes.entities != nullptr) ENTITY.Store(p, front != kNoDraw ? gRes.entities[entitySlot(front)] : 0u);
        return;
    }
#endif
    // The C of its samples (regions/compose_step.slang), where they keep one.
    float sent = 0.0;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) sent += 0.25 * unpackHalf2(words[s].w).y;
    storeEnd(p, ow, sm, sent, edge, front, again, bright);
}
#endif
// A list's walk at a sample: what it starts from, and each of its layers from the front.
Acc startSample(int2 p, uint s) {
#if defined(VIEW_AIR) && defined(VIEW_IDS)
    walkFrom(p, s);
#endif
    return emptyAcc();
}
void layerOn(inout Acc acc, Frag f) {
#if defined(VIEW_AIR) && defined(VIEW_IDS)
    walkTo(acc, f.z);
#endif
    under(acc, f);
}
