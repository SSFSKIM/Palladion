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
BodyAt* viewBodies(AirHead* air) { return (BodyAt*)((uint64_t*)(gRes.shaded + 1) + air->bodies); }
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
// How the surface leans that all four samples see, for the light round the frame's lines (haloLean): by how near what stands is beside it, else by the plane through
// their depths. Nothing where they see several.
float4 leanOfAll(AirHead* air, int2 p) {
    uint id[4];
    float4 z;
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
#ifdef VIEW_LIT
        id[i] = litTriangle[i];
#else
        id[i] = loadMS(gRes.opaqueDraw, p, int(i));
#endif
        z[i] = loadMS(gRes.opaqueDepth, p, int(i));
    }
    if (id[0] == 0u || id[1] == 0u || id[2] == 0u || id[3] == 0u) return float4(0.0);
    const uint draw = drawOf(gRes.shaded, id[0]);
    [ForceUnroll] for (uint i = 1; i < 4; ++i)
        if (id[i] != id[0] && drawOf(gRes.shaded, id[i]) != draw) return float4(0.0);
    const float2 slope = float2(dot(z, float4(-0.4, 1.2, -1.2, 0.4)), dot(z, float4(-1.2, -0.4, 0.4, 1.2)));  // the least squares' over the four places
    const float off = abs(z.x + z.w - z.y - z.z), far = abs(z.x - z.w) + abs(z.y - z.z);
    const float2 own = airLean(air, 0.25 * (z.x + z.y + z.z + z.w), slope) * saturate(2.0 - 4.0 * off / max(far, 1e-30));  // one that folds there has no plane
    const HaloAt halo = *(HaloAt*)((uint64_t*)viewBodies(air) + air->halos);
    const float by = haloAside(halo);
    const float2 size = 2.0 / abs(air->scale);  // the view's
    float4 beside;
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
        const int2 at = p + int(by) * (i == 0u ? int2(1, 0) : i == 1u ? int2(-1, 0) : i == 2u ? int2(0, 1) : int2(0, -1));
        beside[i] = all(at >= 0) && all(float2(at) + 0.5 < size) ? 1.0 / airDistance(air, loadMS(gRes.opaqueDepth, at, 0)) : 0.0;
    }
    return haloLean(1.0 / airDistance(air, z.x), beside, by, own);
}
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
    if (air->layers == 0u && !airGlows(air)) return;
    float4 s;
    [ForceUnroll] for (uint i = 0; i < 4; ++i)
#ifdef VIEW_LIT
        s[i] = litAlong[i] > 0.0 ? litAlong[i] : airDistance(air, 0.0);
#else
        s[i] = airDistance(air, loadMS(gRes.opaqueDepth, p, int(i)));
#endif
    WordsInAir those = {words};
    float4 lean = float4(0.0);
    if (airGlows(air)) lean = leanOfAll(air, p);
    samplesInAir(air, float2(p) + 0.5, s, those, line, lean);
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
// A sample's stack ended by what the pixel has stored: its opaque surface or the background, as endStack ends it. The
// front stays unnamed where no layer is: its entity is stored already.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    const uint edge = gRes.outEdge.Load(p);
    float4 ow, l;
    if (edge != 0u) {
        uint* w = gRes.store + 16u * (edge - 1u) + 4u * s;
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

#if defined(VIEW_IDS) && !defined(VIEW_GLASS)
// Of a pixel whose opaque surfaces are stored by their areas (edges_store.slang) what the layers before them leave of that: the areas' mean is seen
// through the layers as the samples' is, where they let as much through at each. Where they don't, a layer ends in the pixel, and what lies behind
// it the samples tell. False: it is as the samples have it.
bool areasBehind(uint edge, int2 p, float4 left, inout uint4 words[4], inout float4 ow, inout float3 sm, inout float bright) {
    uint4* had = (uint4*)(gRes.store + 16u * (edge - 1u));
    if ((had[3].w >> 16 & ~7u) != (0xc800u | 8u)) return false;  // place_picture.slang's kGapMark, by area
    if (any(abs(left - left.x) > 1.0 / 512.0)) return false;
    float4 own_ow = float4(0), new_ow = float4(0);
    float3 own_s = float3(0), new_s = float3(0);
    [ForceUnroll] for (uint j = 0; j < 4; ++j) {
        const uint4 h = had[j], n = words[j];
        own_ow += 0.25 * float4(unpackHalf2(h.x), unpackHalf2(h.y)), own_s += 0.25 * float3(unpackHalf2(h.z), unpackHalf2(h.w).x);
        new_ow += 0.25 * float4(unpackHalf2(n.x), unpackHalf2(n.y)), new_s += 0.25 * float3(unpackHalf2(n.z), unpackHalf2(n.w).x);
    }
    ow = roundHalf4(max(new_ow + left.x * (gRes.outOW.Load(p) - own_ow), 0.0));
    sm = roundHalf3(max(new_s + left.x * (gRes.outS.Load(p).rgb - own_s), 0.0));
    // And as much of what they show beside its picture.
    float most = 0.0;
    [ForceUnroll] for (uint j = 0; j < 4; ++j) {
        const uint gap = had[j].w & 0xffff0000u;
        const float much = j == 3u ? 0.0 : left.x * unpackHalf2(gap & 0x7fff0000u).y;
        words[j].w = (words[j].w & 0xffffu) | (j == 3u ? gap : 0x80000000u | packHalf2(0.0, much));
        most = max(most, much);
    }
    bright = brightOf(ow.rgb + most, sm);
    return true;
}
#endif

// The products of a pixel whose four samples end as `words`; `again` where it has stored its opaque samples before, and `left` what the layers
// folded over them let through at each.
void storePixel(uint4 words[4], int2 p, uint front, bool again = false, float4 left = float4(0)) {
    float4 ow;
    float3 sm;
    bool differ;
    combineSamples(words[0], words[1], words[2], words[3], ow, sm, differ);
#if defined(VIEW_IDS) && defined(VIEW_AIR) && defined(VIEW_LIT)
    // Two things of one colour are two all the same where the air between them is laid over them later.
    bool distances = false;
    if (gBare) {
        const float2 ends = float2(max(max(gNear.x, gNear.y), max(gNear.z, gNear.w)), min(min(gNear.x, gNear.y), min(gNear.z, gNear.w)));
        distances = ends.x - ends.y > 0.05 * ends.x;
        differ = differ || distances;
    }
#endif
    uint edge = 0;
    float bright = brightOf(ow.rgb, sm);
#ifdef VIEW_IDS
    if (again) {
        const uint before = gRes.outEdge.Load(p);
        if (before != 0u && left.x > 0.0 && areasBehind(before, p, left, words, ow, sm, bright)) differ = true;
    }
#endif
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
        // Below 0 where its samples have airs of their own, and are there to say so: a snowflake's is not a quarter of all the mist behind it.
        const float mean = dot(gNear, float4(0.25));
        gRes.outS.Store(p, float4(sm, distances && edge != 0u ? -mean : mean));
        gRes.outEdge.Store(p, edge);
        raiseLight(gRes.store, uint2(p), gScene.step[0].size.x, bright);
        if (gRes.entities != nullptr) ENTITY.Store(p, front != kNoDraw ? gRes.entities[entitySlot(front)] : 0u);
        return;
    }
#endif
    // The C of its samples (regions/compose_step.slang), where they keep one.
    float sent = 0.0;  // the gap of areas has their place, below 0
#ifdef VIEW_AIR
    sent = sentOfAll(words);
#else
    [ForceUnroll] for (uint s = 0; s < 4; ++s) sent += 0.25 * max(unpackHalf2(words[s].w).y, 0.0);
#endif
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
