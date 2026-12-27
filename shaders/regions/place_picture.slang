#pragma once
// The picture at a place of the pixel, and a pixel's from its four, the one copy: what the light, its cover and what shows
// without a look come to on the screen. The including kernel has `float3 toneMap(float3)`, the view transform to linear light, and
// `float exposureOfLook()`, by which that multiplies its light first.
//
// Light is averaged over the shutter, the picture over the pixel's area (root I4, "The picture at a place of the pixel"). So
// each of the pixel's four 3D samples keeps means of its own over the steps of a run, and the view runs on those.
#include "../common/palladion/light_colour.slang"
#include "alike.slang"
// One place's sums over the instants of a run, or an instant's own values.
struct Parts {
    float4 ow;  // O: what shows there without the view, the background and in-world content; and W: how much the scene covers
    float4 s;   // S: the scene's light; and C: at each instant W times the light's luminance
};
// An instant's, with its C: the one place that says what C is. The light of surfaces counts by the cover W, in which a shown
// thing before them (a card, an unlit pane) has taken its share and a lit half-opaque one has not. A density sends more
// light than it covers: `stored` is C where the view keeps one (the eighth half of a sample's record), 0 where it doesn't.
Parts placeWith(float4 ow, float3 s, float stored = 0.0) {
    return { ow, float4(s, stored > 0.0 ? stored : ow.w * lightLuminance(s)) };
}
void gather(inout Parts to, Parts p, float share = 1.0) { to.ow += share * p.ow; to.s += share * p.s; }
// What a pixel shows beside the picture of its mean light: the mean of its places' pictures, less that. A view that has looked at its
// pixels' places already (view3d/edges_pick.slang) keeps it, and whoever shows such a pixel as it stands takes it, looks once, and
// asks no place. It lies in the last halves of the samples' records, where a C is never below 0: how much in the first three, and which of
// them are below 0 in the fourth, behind a mark. By area: the pixel's mean light is that of its surfaces' areas and not of its samples
// (view3d/edges_store.slang).
static const uint kGapMark = 0xc800u, kGapByArea = 8u;
uint4 gapWords(float3 gap, bool by_area = false) {
    const uint3 much = uint3(packHalf2(abs(gap.x), 0.0), packHalf2(abs(gap.y), 0.0), packHalf2(abs(gap.z), 0.0)), below = uint3(gap < 0.0);
    return uint4(0x8000u | much, kGapMark | (by_area ? kGapByArea : 0u) | below.x | below.y << 1u | below.z << 2u) << 16u;
}
bool gapOf(uint4* samples, out float3 gap) {
    const uint4 w = uint4(samples[0].w, samples[1].w, samples[2].w, samples[3].w) >> 16u;
    gap = float3(unpackHalf2(w.x & 0x7fffu).x, unpackHalf2(w.y & 0x7fffu).x, unpackHalf2(w.z & 0x7fffu).x);
    gap = select((w.w >> uint3(0u, 1u, 2u) & 1u) != 0u, -gap, gap);
    return (w.w & ~(7u | kGapByArea)) == kGapMark;
}

// The picture there from the sums over `m` instants. `o` is the cover at which the light was sent. Where a thing was there
// for a part of the time and nothing shows behind it, that is the thing's own, and all of the exposure goes through the view
// as before a black wall; before what shows by itself, the thing covers it for its share of the time; k is between the two.
// Where nothing changed o is W, and opacity stays opacity.
// `front`: what stands before all of that and is not in it, its light F and how much it takes of what is behind (V), means over the
// run: `k` is then O / (1 - W - V), what shows by itself of the room that the thing and they leave, for F shows whatever the thing does.
#ifdef AIRED
// Of the pixel at hand (shutter.slang): whether for a part of the time light that the air shows as it is lies over scene light, which is itself shown as it is then
// (airOverSum). That is no other thing that shows by itself: the light of the rest of the time keeps its share, or what stands still would be brighter wherever
// such a light went by.
static bool airMixed = false;
#endif
float3 placePicture(Parts p, float m, float4 front = float4(0)) {
    const float3 shown = p.ow.xyz / m;
    const float W = p.ow.w / m, y = lightLuminance(p.s.xyz);
#ifdef AIRED
    const float o = y > 0.0 && !airMixed ? saturate(p.s.w / y) : W;
#else
    const float o = y > 0.0 ? saturate(p.s.w / y) : W;
#endif
    float3 k = float3(1);
    if (abs(o - W) > 1.0 / 65536.0) k = saturate(shown / max(1.0 - W - front.w, 1.0 / 65536.0));
    float3 r = shown + front.xyz;
    // The two covers in turn, the second one seldom, by one copy of the view: a loop whose turns are known before would be two.
    const float3 whole = k * W, own = (1.0 - k) * o;
    const uint end = any(own > 0.0) ? 2u : 1u;
    [loop] for (uint i = any(whole > 0.0) ? 0u : 1u; i < end; ++i) r += (i == 0u ? whole : own) * toneMap(p.s.xyz / (i == 0u ? p.ow.w : o * m));
    return r;
}

// A pixel's places: all as the first unless they are apart.
struct Places {
    Parts at[4];
    bool apart;
};
Places everywhere(Parts p) {
    Places all;
    all.apart = false;
    all.at[0] = p;
    [ForceUnroll] for (uint j = 1; j < 4; ++j) all.at[j] = { float4(0), float4(0) };
    return all;
}
Parts placeAt(Places p, uint j) {
    if (j == 0u || !p.apart) return p.at[0];
    if (j == 1u) return p.at[1];
    if (j == 2u) return p.at[2];
    return p.at[3];
}
void gather(inout Places to, Places p, float share = 1.0) {
    if (p.apart && !to.apart) {
        [ForceUnroll] for (uint j = 1; j < 4; ++j) to.at[j] = to.at[0];
        to.apart = true;
    }
    gather(to.at[0], p.at[0], share);
    if (!to.apart) return;
    [ForceUnroll] for (uint j = 1; j < 4; ++j) {
        if (p.apart) gather(to.at[j], p.at[j], share);
        else gather(to.at[j], p.at[0], share);
    }
}
// Whether light from `low` to `high`, sums over `m`, can go through the view as its mean.
bool alike(float3 low, float3 high, float m) { return alikeLight(low, high, m / exposureOfLook()); }
// A pixel's four places one after another: a kernel holds one at a time, for with all of them in registers fewer of its threads run at
// once, and that costs more than the reads and the views of all four.
// `one`: whether the view knows without them that all are the first.
interface IPlaces { Parts place(uint j); bool one(); }
struct Held : IPlaces {
    Places p;
    Parts place(uint j) { return placeAt(p, j); }
    bool one() { return !p.apart; }
};
// A pixel's light as one, and from what to what its places have of it: `may` where it can stand for them if those are near enough.
struct Mean {
    Parts p;
    float3 low, high;
    bool may;
};
Mean onlyOf(Parts p) { return { p, float3(0), float3(0), true }; }
// Of an instant's places that light of surfaces, sent at the cover they have: nothing is to be chosen between two covers then, and
// what a place covers less of counts for less. Of anything else none, but where all four are one.
Mean meanOf<P : IPlaces>(P p, float4 q, float m) {
    const Parts first = p.place(0u);
    if (p.one()) return onlyOf(first);
    Mean mean = { { float4(0), float4(0) }, float3(1e30), float3(0), m == 1.0 };
    bool same = true;
    [ForceUnroll] for (uint j = 0; j < 4; ++j) {
        Parts a = first;
        if (j != 0u) a = p.place(j);
        same = same && all(a.ow == first.ow) && all(a.s == first.s);
        gather(mean.p, a, q[j]);
        mean.may = mean.may && a.s.w == a.ow.w * lightLuminance(a.s.xyz);
        if (a.ow.w <= 0.0) continue;
        mean.low = min(mean.low, a.s.xyz / a.ow.w);
        mean.high = max(mean.high, a.s.xyz / a.ow.w);
    }
    if (same) return onlyOf(first);
    mean.p = placeWith(mean.p.ow, mean.p.s.xyz);
    return mean;
}
bool nearEnough(Mean a, float m) { return a.may && alike(a.low, a.high, m); }
// What place j's picture counts for, `q` being the places' shares: for all of them that are the same as it, of which the first counts.
Parts shareOf<P : IPlaces>(P p, uint j, float4 q, out float share) {
    const Parts own = p.place(j);
    share = q[j];
    bool first = true;
    [loop] for (uint k = 0; k < 4u; ++k) {
        if (k == j) continue;
        const Parts other = p.place(k);
        if (any(other.ow != own.ow) || any(other.s != own.s)) continue;
        if (k < j) first = false;
        else share += q[k];
    }
    if (!first) share = 0.0;
    return own;
}
// The pixel's from sums over `m`: by one view of the mean where that is near enough, and else the view once for each different place.
float3 pixelPicture<P : IPlaces>(P p, float4 q, float m, Mean mean) {
    if (nearEnough(mean, m)) return placePicture(mean.p, m);
    float3 sum = float3(0);
    [loop] for (uint j = 0; j < 4u; ++j) {
        float share;
        const Parts own = shareOf(p, j, q, share);
        if (share > 0.0) sum += share * placePicture(own, m);
    }
    return sum;
}
