// What is flat and see-through over a pixel, read by the resolve: the partly covered tiles of cards, and films, the meshes
// that lie in one plane. sort_cards.slang sets a bit for each card in each 8 x 8 pixels that it may show in, film_bins.slang
// one for each film in those that it covers whole: elsewhere the raster puts it on the pixels' lists. A pixel without a list has its flat things folded here, over
// its opaque samples; where it has one they join it.
#pragma once
#include "flat_bins.slang"
// A bit for each, in the order of their records. Of more than 32 the first word says which others are not zero.
struct FlatBits {
    uint* at;
    uint top, base, bits;
    __init(FlatDraws* d, int2 p) {
        const uint words = d->words;
        at = flatBin(d, gScene.step[0].size.x, uint2(p));
        base = 0u, top = words > 1u ? at[0] : 0u, bits = words == 1u ? at[0] : 0u;
    }
    [mutating] bool more() {
        if (bits != 0u) return true;
        if (top == 0u) return false;
        const uint word = firstbitlow(top);
        top &= top - 1u, base = 32u * word, bits = at[1u + word];
        return true;
    }
    [mutating] uint next() {
        const uint k = base + firstbitlow(bits);
        bits &= bits - 1u;
        return k;
    }
};
// A pixel's opaque samples, which hide what lies behind them.
struct FlatGround {
    uint id[4];
    float depth[4];
    __init(int2 p) {
        [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = loadMS(gRes.opaqueDraw, p, int(s)), depth[s] = loadMS(gRes.opaqueDepth, p, int(s));
    }
};
// One of them at a pixel: the depth of its plane there with its two slopes, and the samples it shows in, none where it doesn't.
struct Flat {
    float3 z;
    uint samples;
    uint draw;
    bool film;
    Film of;         // where it is one
    LayerSpot spot;  // where it is a card
    float depth(uint s) { return s < 4u ? sampleDepthAt(z.x, z.yz, s) : z.x; }
};
float2 fromMiddle(int2 p) { return float2(p) + 0.5 - 0.5 * float2(gScene.step[0].size.xy); }
Flat filmAt(Film film, int2 p, FlatGround ground) {
    Flat f;
    const float2 at = fromMiddle(p);
    f.film = true, f.of = film, f.draw = film.draw, f.samples = 0u;
    f.spot = {};
    f.z = float3(film.depth.x * at.x + film.depth.y * at.y + film.depth.z, film.depth.xy);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float z = f.depth(s);
        if (ground.id[s] == 0u || z > ground.depth[s] || (z == ground.depth[s] && film.draw > drawOf(gRes.shaded, ground.id[s]))) f.samples |= 1u << s;
    }
    return f;
}
// A card's own opaque tiles hold their samples themselves.
Flat flatAt(uint k, int2 p, FlatGround ground) {
    FlatDraws* flats = flatDraws(gRes.shaded);
    if (k >= flats->cards) return filmAt(((Film*)(flats->films + 12))[k - flats->cards], p, ground);
    CardPicture* cards = cardPictures(gRes.shaded);
    const CardPicture c = cards[k];
    Flat f;
    f.film = false, f.of = {};
    f.z = float3(0), f.samples = 0u, f.draw = c.draw, f.spot = cardSpot(gRes.shaded, cards, c, uint2(p));
    if ((f.spot.word & 7u) == LAYER_EMPTY) return f;
    const DrawRec q = gScene.draws[gScene.draws[c.draw].meta.w];
    f.z = cardPlaneDepth(q.mvp[0], q.mvp[1], q.mvp[2], q.mvp[3], p);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float at = f.depth(s);
        if (ground.id[s] == 0u || (ground.id[s] != c.id && (at > ground.depth[s] || (at == ground.depth[s] && c.draw > drawOf(gRes.shaded, ground.id[s]))))) f.samples |= 1u << s;
    }
    return f;
}
// Its light times alpha, display-linear or, of a film that is `lit`, radiance, and its alpha.
float4 flatLight(Flat f, int2 p, out bool lit) {
    lit = false;
    if (!f.film) return cardLight(f.spot);
    const DrawRec d = SHADED->draws[f.draw];
    lit = (d.meta.x & kFlagDisplay) == 0u;
    float3 c = d.base.rgb;
    if (lit) {
        FilmSight* sight = (FilmSight*)flatDraws(gRes.shaded)->films;
        const float2 at = fromMiddle(p);
        const float3 ahead = sight->across.xyz * at.x + sight->down.xyz * at.y + sight->ahead.xyz;
        c = sceneRadiance<kLightsDynamic>(d, SHADED->step[0].camPos.xyz + ahead, f.of.normal, f.of.front != 0u);
    }
    // As a list's node keeps it.
    return float4(unpackHalf2(packHalf2(c.r * d.base.a, c.g * d.base.a)), unpackHalf2(packHalf2(c.b * d.base.a, d.base.a)));
}

struct FlatFold {
    float3 light[4];
    float4 lit[4];  // radiance times alpha, and the alpha that goes with it
    float left[4];
    uint open, changed;
    uint front;     // the draw nearest at the first sample
    __init() {
        [ForceUnroll] for (uint s = 0; s < 4; ++s) light[s] = float3(0), lit[s] = float4(0), left[s] = 1.0;
        open = 15u, changed = 0u, front = kNoDraw;
    }
    [mutating] void under(Flat f, uint samples, int2 p) {
        const uint m = f.samples & samples & open;
        if (m == 0u) return;
        bool scene;
        const float4 v = flatLight(f, p, scene);
        changed |= m;
        if ((m & 1u) != 0u && front == kNoDraw && v.a > 0.0) front = f.draw << 16;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            if ((m >> s & 1u) == 0u) continue;
            if (scene) lit[s] += left[s] * v;
            else light[s] += left[s] * v.rgb;
            left[s] *= 1.0 - v.a;
            if (left[s] <= 0.0) open &= ~(1u << s);
        }
    }
};
static const uint kFlatMost = 8u;
// Folds them by their depth at sample `at`, or at the pixel's middle for 4, into `samples`; of equal depth the one whose
// record comes first is in front. The nearest eight are kept in order and folded; where light still comes through, the
// next eight behind them, and so on. False, and what is folded is of no use, where two of them cross between the samples.
bool foldFlat(int2 p, FlatGround ground, uint at, uint samples, inout FlatFold fold) {
    FlatDraws* draws = flatDraws(gRes.shaded);
    float lastDepth = 2.0;
    uint last = 0u;
    Flat before;
    bool first = true;
    for (;;) {
        float depth[kFlatMost];
        uint which[kFlatMost];
        uint count = 0u;
        [ForceUnroll] for (uint i = 0; i < kFlatMost; ++i) depth[i] = -1.0, which[i] = 0xFFFFFFFFu;
        FlatBits bits = FlatBits(draws, p);
        while (bits.more()) {
            uint k = bits.next();
            const Flat f = flatAt(k, p, ground);
            float z = f.depth(at);
            if ((f.samples & samples) == 0u || !(z < lastDepth || (z == lastDepth && k > last))) continue;
            ++count;
            [ForceUnroll] for (uint i = 0; i < kFlatMost; ++i)
                if (z > depth[i] || (z == depth[i] && k < which[i])) {
                    const float d = depth[i];
                    const uint w = which[i];
                    depth[i] = z, which[i] = k, z = d, k = w;
                }
        }
        for (uint n = min(count, kFlatMost); n != 0u; --n) {
            const Flat f = flatAt(which[0], p, ground);
            if (at == 4u && !first) {
                bool crossed = false;
                [ForceUnroll] for (uint s = 0; s < 4; ++s) crossed = crossed || f.depth(s) > before.depth(s);
                if (crossed) return false;
            }
            fold.under(f, samples, p);
            if ((fold.open & samples) == 0u) return true;
            before = f, first = false, lastDepth = depth[0], last = which[0];
            [ForceUnroll] for (uint i = 1; i < kFlatMost; ++i) depth[i - 1u] = depth[i], which[i - 1u] = which[i];
        }
        if (count <= kFlatMost) return true;
    }
    return true;
}
void flatsOver(int2 p, inout uint4 words[4], inout uint front) {
    FlatDraws* draws = flatDraws(gRes.shaded);
    if (draws->words == 0u) return;
    FlatBits bits = FlatBits(draws, p);
    if (!bits.more()) return;
    const FlatGround ground = FlatGround(p);
    FlatFold fold = FlatFold();
    if (draws->ordered != 0u) {  // their records are in order at every pixel
        while (fold.open != 0u && bits.more()) fold.under(flatAt(bits.next(), p, ground), 15u, p);
    } else if (!foldFlat(p, ground, 4u, 15u, fold)) {
        fold = FlatFold();
        for (uint s = 0; s < 4; ++s) foldFlat(p, ground, s, 1u << s, fold);
    }
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        if ((fold.changed >> s & 1u) == 0u) continue;
        const uint4 w = words[s];
        const float4 ow = float4(unpackHalf2(w.x), unpackHalf2(w.y));
        const float3 l = float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
        const float left = fold.left[s];
        const float3 o = fold.light[s] + left * ow.rgb, r = fold.lit[s].rgb + left * l;
        words[s] = uint4(packHalf2(o.r, o.g), packHalf2(o.b, fold.lit[s].a + left * ow.w), packHalf2(r.r, r.g), packHalf2(r.b, 0.0));
    }
    if (fold.front != kNoDraw) front = fold.front;
}
// Where the pixel has a list they join it, in any order: how many links they add. The nodes are taken eight at a time
// (abi.h's kFlatNodes); their counter lies before the report, and a negative step from a pointer reaches other memory on
// an L4, so its address is worked out in 64 bits.
static const uint kFlatNodes = 8u;
uint flatsJoin(int2 p, uint pixel) {
    FlatDraws* draws = flatDraws(gRes.shaded);
    if (draws->words == 0u) return 0u;
    FlatBits any = FlatBits(draws, p);
    if (!any.more()) return 0u;
    const FlatGround ground = FlatGround(p);
    uint all = 0u;
    for (FlatBits bits = FlatBits(draws, p); bits.more();) all += flatAt(bits.next(), p, ground).samples != 0u ? 1u : 0u;
    if (all == 0u) return 0u;
    BumpCounter* pool = (BumpCounter*)(uint64_t(gRes.report) - 16ull);
    uint n = 0u, base = 0u, head = gRes.heads[pixel];
    for (FlatBits bits = FlatBits(draws, p); bits.more() && n < all;) {
        const Flat f = flatAt(bits.next(), p, ground);
        if (f.samples == 0u) continue;
        if (n % kFlatNodes == 0u) {
            const uint take = min(all - n, kFlatNodes);
            base = bumpTakeGuarded(pool, 8u * take);
            if (bumpRefused(base)) {  // the frame is drawn again with a pool for all of them
                bumpRest(pool, 8u * (all - n - take));
                break;
            }
        }
        bool scene;
        const float4 v = flatLight(f, p, scene);
        uint* w = gRes.nodes + base + 8u * (n % kFlatNodes);
        w[0] = head, w[1] = asuint(f.z.x), w[2] = asuint(f.z.y), w[3] = asuint(f.z.z);
        w[4] = f.draw << 16, w[5] = packHalf2(v.r, v.g), w[6] = packHalf2(v.b, v.a), w[7] = f.samples;
        head = base / 8u + n % kFlatNodes + 1u;
        ++n;
    }
    gRes.heads[pixel] = head;
    return n;
}
