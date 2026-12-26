// What a pixel of a stored view keeps, from its four samples' words. Every resolve ends here: pixels.slang's one thread a
// pixel, a list's four, and a long list's group.
#pragma once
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
uint4 shownWords(float3 c) { return uint4(packHalf2(c.r, c.g), packHalf2(c.b, 0.0), 0u, 0u); }
struct WordsInAir : AirSamples {
    uint4 words[4];
    [mutating] void seen(uint those, AirSum sum) {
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
        AirOnShown shown;
        if ((those & ~lit) != 0u) shown = airOnShown(air, sum);
        const Air a = airOver(sum);
        uint4 before = uint4(0), after = uint4(0);
        [ForceUnroll] for (uint i = 0; i < 4; ++i) {
            if ((those >> i & 1u) == 0u) continue;
            const uint4 w = words[i];
            if ((lit >> i & 1u) == 0u) {
                words[i] = shownWords(shown.over(float3(unpackHalf2(w.x), unpackHalf2(w.y).x)));
                continue;
            }
            const float3 l = float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
            if (!mixes) {
                const float3 r = a.left * l + a.light;
                words[i] = uint4(packHalf2(a.shown.r, a.shown.g), packHalf2(a.shown.b, a.leftWeight + a.weight), packHalf2(r.r, r.g), packHalf2(r.b, 0.0));
                continue;
            }
            if (any(before != w)) before = w, after = shownWords(airOnLit(air, sum, l));  // most often all four are one
            words[i] = after;
        }
    }
};
void wordsInAir(int2 p, inout uint4 words[4]) {
    AirHead* air = viewAir();
    float4 s;
    [ForceUnroll] for (uint i = 0; i < 4; ++i)
#ifdef VIEW_LIT
        s[i] = litAlong[i] > 0.0 ? litAlong[i] : airDistance(air, 0.0);
#else
        s[i] = airDistance(air, loadMS(gRes.opaqueDepth, p, int(i)));
#endif
    WordsInAir those = {words};
    samplesInAir(air, float2(p) + 0.5, s, those);
    words = those.words;
}
#endif
// A sample's light, `s` with its C in `sent`, over `ow` of its own, where things before it bring the whole to `now`. By root
// I4's rule what shows there says how much is seen of light beyond its cover, and that takes what stands before the light
// for what is behind it: the light is made what gives the picture that it has over its own. Without this a glow on paper
// is three times as strong where a pane of glass is before it.
void overItsOwn(inout float3 s, inout float sent, float4 ow, float4 now) {
    const float y = lightLuminance(s);
    if (!(sent > 0.0) || !(y > 0.0)) return;
    const float o = saturate(sent / y), W = ow.w;
    // x / (1 + x) for the look, which is not known here.
    const float3 alone = s / (1.0 + s / max(o, 1e-4)), covering = W > 1e-4 ? s / (1.0 + s / W) : float3(0);
    const float3 was = lerp(alone, covering, saturate(ow.rgb / max(1.0 - W, 1e-4))), is = lerp(alone, covering, saturate(now.rgb / max(1.0 - now.w, 1e-4)));
    s *= clamp((was + 1e-6) / (is + 1e-6), 0.0, 8.0);
    const float then = lightLuminance(s);
    sent = saturate(o * then / y) * then;
}
#ifdef VIEW_CARDS
#include "flat_walk.slang"
#endif
#include "area_record.slang"
#define VIEW_AREAS  // whose pixels may be stored by area
uint4* recordAt(uint edge) { return (uint4*)(gRes.store + 16u * ((edge & ~kByArea) - 1u)); }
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
    // Root I4's C, where the pixel keeps one: what is shown before the light takes from its cover, and what is lit does not.
    float sent = edge != 0u ? l.a : max(-l.a, 0.0);
    float3 light = l.rgb;
    const float own = lightLuminance(acc.S), open = acc.T + acc.W;
    acc.O += acc.T * ow.rgb;
    acc.W += acc.T * ow.w;
    if (open < 1.0) overItsOwn(light, sent, ow, float4(acc.O, acc.W));
    acc.S += acc.T * light;
    const float c = sent > 0.0 ? acc.W * own + open * acc.T * sent : 0.0;
    return uint4(packHalf2(acc.O.r, acc.O.g), packHalf2(acc.O.b, acc.W), packHalf2(acc.S.r, acc.S.g), packHalf2(acc.S.b, c));
}
#else
// A sample's stack ended by its opaque surface or the background.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    uint od = loadMS(gRes.opaqueDraw, p, int(s));
    float4 oc = od != 0u ? loadMS(gRes.opaqueColor, p, int(s)) : float4(0);
    return endStack(acc, od, oc.rgb, oc.a > 0.5, gScene.step[0].background.rgb);
}
#endif

void storeEnd(int2 p, float4 ow, float3 sm, float sent, uint edge, uint front, bool again) {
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
// The same of a pixel by area, whose lights end as these (edges_store.slang has stored it, and what it shows beside its mean light is
// no longer so).
void storeAreas(uint4 words[4], uint4 fifth, uint edge, int2 p, uint front) {
    uint4* record = recordAt(edge);
    const AreaShares its = areaShares(record);
    float4 ow = float4(0);
    float3 sm = float3(0);
    float sent = 0.0, all = 0.0;
    uint4 first = uint4(0);
    bool differ = false;
    [ForceUnroll] for (uint k = 0; k < 5; ++k) {
        uint4 w = fifth;
        float share = its.fifth;
        if (k < 4u) w = words[min(k, 3u)], share = its.own[min(k, 3u)];
        if (!(share > 0.0)) continue;
        if (all == 0.0) first = w;
        differ = differ || any(w != first);
        const float2 last = unpackHalf2(w.w);
        ow += share * float4(unpackHalf2(w.x), unpackHalf2(w.y)), sm += share * float3(unpackHalf2(w.z), last.x), sent += share * last.y;
        all += share;
    }
    if (differ) {
        [ForceUnroll] for (uint k = 0; k < 4; ++k) record[k] = words[k];
        record[kAreaFifth] = fifth;
        record[kAreaShares].z &= ~kHasGap;
        ow = roundHalf4(ow / all), sm = roundHalf3(sm / all), sent /= all;
    } else {
        const float2 last = unpackHalf2(first.w);
        ow = float4(unpackHalf2(first.x), unpackHalf2(first.y)), sm = float3(unpackHalf2(first.z), last.x), sent = last.y;
    }
    storeEnd(p, ow, sm, sent, differ ? edge : 0u, front, true);
}
#endif

// The products of a pixel whose four samples end as `words`; `again` where it has stored its opaque samples before.
void storePixel(uint4 words[4], int2 p, uint front, bool again = false) {
    float4 ow;
    float3 sm;
    bool differ;
    combineSamples(words[0], words[1], words[2], words[3], ow, sm, differ);
    uint edge = 0;
    if (differ) {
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
    // The C of its samples (regions/compose_step.slang), where they keep one.
    float sent = 0.0;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) sent += 0.25 * unpackHalf2(words[s].w).y;
    storeEnd(p, ow, sm, sent, edge, front, again);
}
#endif
