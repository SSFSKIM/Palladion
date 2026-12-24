// What is flat and see-through over a pixel, read by the resolve: the partly covered tiles of cards. sort_cards.slang sets a
// bit for each card in each 8 x 8 pixels that it may show in. A pixel without a list has its flat things folded here, over
// its opaque samples; where it has one they join it.
#pragma once
// A bit for each, in the order of their records. Of more than 32 the first word says which others are not zero.
struct FlatBits {
    uint* at;
    uint top, base, bits;
    __init(CardDraws* d, int2 p) {
        const uint words = d->words;
        at = d->bins + (words > 1u ? words + 1u : words) * (uint(p.y) / 8u * ((gRes.shaded->step[0].size.x + 7u) / 8u) + uint(p.x) / 8u);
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
    uint draw[4];  // one more than the draw's number, 0 where there is none
    float depth[4];
    __init(int2 p) {
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
#ifdef VIEW_GLASS
            const float code = loadMS(gRes.raster, p, int(s)).w;
            draw[s] = code == 0.0 ? 0u : drawOf(code) + 1u;
#else
            const uint id = loadMS(gRes.opaqueDraw, p, int(s));
            draw[s] = id == 0u ? 0u : drawOf(gRes.shaded, id) + 1u;
#endif
            depth[s] = loadMS(gRes.opaqueDepth, p, int(s));
        }
    }
};
// One of them at a pixel: the depth of its plane there with its two slopes, and the samples it shows in, none where it doesn't.
struct Flat {
    float3 z;
    uint samples;
    uint draw;
    LayerSpot spot;
    float depth(uint s) { return s < 4u ? sampleDepthAt(z.x, z.yz, s) : z.x; }
};
// Its own opaque tiles hold their samples themselves.
Flat flatAt(uint k, int2 p, FlatGround ground) {
    CardPicture* cards = cardPictures(gRes.shaded);
    const CardPicture c = cards[k];
    Flat f;
    f.z = float3(0), f.samples = 0u, f.draw = c.draw, f.spot = cardSpot(gRes.shaded, cards, c, uint2(p));
    if ((f.spot.word & 7u) == LAYER_EMPTY) return f;
    const DrawRec q = gRes.shaded->draws[gRes.shaded->draws[c.draw].meta.w];
    f.z = cardPlaneDepth(q.mvp[0], q.mvp[1], q.mvp[2], q.mvp[3], p);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float at = f.depth(s);
        const uint before = ground.draw[s];
        if (before == 0u || (before != c.draw + 1u && (at > ground.depth[s] || (at == ground.depth[s] && c.draw + 1u > before)))) f.samples |= 1u << s;
    }
    return f;
}
// Its light times alpha, display-linear, and its alpha.
float4 flatLight(Flat f) { return cardLight(f.spot); }

struct FlatFold {
    float3 light[4];
    float left[4];
    uint open, changed;
#ifdef VIEW_GLASS
    uint front;  // of the nearest one: its depth and draw, as tier1_list.slang keeps them
#endif
    __init() {
        [ForceUnroll] for (uint s = 0; s < 4; ++s) light[s] = float3(0), left[s] = 1.0;
        open = 15u, changed = 0u;
#ifdef VIEW_GLASS
        front = 0u;
#endif
    }
    [mutating] void under(Flat f, uint samples) {
        const uint m = f.samples & samples & open;
        if (m == 0u) return;
        const float4 v = flatLight(f);
        if (all(v == 0.0)) return;  // a tile that shows something, and nothing here: what moves here is another's
#ifdef VIEW_GLASS
        [ForceUnroll] for (uint s = 0; s < 4; ++s)
            if (((m & ~changed) >> s & 1u) != 0u) front = max(front, f2h(keptDepth(f.depth(s), gRes.layer->range)) << 16 | (f.draw + 0x400u));
#endif
        changed |= m;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            if ((m >> s & 1u) == 0u) continue;
            light[s] += left[s] * v.rgb;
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
    CardDraws* draws = cardDraws(gRes.shaded, cardPictures(gRes.shaded)[0]);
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
            fold.under(f, samples);
            if ((fold.open & samples) == 0u) return true;
            before = f, first = false, lastDepth = depth[0], last = which[0];
            [ForceUnroll] for (uint i = 1; i < kFlatMost; ++i) depth[i - 1u] = depth[i], which[i - 1u] = which[i];
        }
        if (count <= kFlatMost) return true;
    }
    return true;
}
// All of a pixel's; false where none shows.
bool flatsFold(int2 p, out FlatFold fold) {
    fold = FlatFold();
    CardDraws* draws = cardDraws(gRes.shaded, cardPictures(gRes.shaded)[0]);
    if (draws->words == 0u) return false;
    FlatBits bits = FlatBits(draws, p);
    if (!bits.more()) return false;
    const FlatGround ground = FlatGround(p);
    if (draws->ordered != 0u) {  // their records are in order at every pixel
        while (fold.open != 0u && bits.more()) fold.under(flatAt(bits.next(), p, ground), 15u);
    } else if (!foldFlat(p, ground, 4u, 15u, fold)) {
        fold = FlatFold();
        for (uint s = 0; s < 4; ++s) foldFlat(p, ground, s, 1u << s, fold);
    }
    return fold.changed != 0u;
}
#ifndef VIEW_GLASS
void flatsOver(int2 p, inout uint4 words[4]) {
    FlatFold fold;
    if (!flatsFold(p, fold)) return;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        if ((fold.changed >> s & 1u) == 0u) continue;
        const uint4 w = words[s];
        const float4 ow = float4(unpackHalf2(w.x), unpackHalf2(w.y));
        const float3 l = float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
        const float left = fold.left[s];
        const float3 o = fold.light[s] + left * ow.rgb, r = left * l;
        words[s] = uint4(packHalf2(o.r, o.g), packHalf2(o.b, left * ow.w), packHalf2(r.r, r.g), packHalf2(r.b, 0.0));
    }
}
#endif
// Where the pixel has a list they join it, in any order: how many links they add. The nodes are taken eight at a time
// (abi.h's kFlatNodes); their counter lies before the report, and a negative step from a pointer reaches other memory on
// an L4, so its address is worked out in 64 bits.
static const uint kFlatNodes = 8u;
uint flatsJoin(int2 p, uint pixel) {
    CardDraws* draws = cardDraws(gRes.shaded, cardPictures(gRes.shaded)[0]);
    if (draws->words == 0u) return 0u;
    FlatBits any = FlatBits(draws, p);
    if (!any.more()) return 0u;
    const FlatGround ground = FlatGround(p);
    uint most = 0u;
    for (FlatBits bits = FlatBits(draws, p); bits.more();) most += flatAt(bits.next(), p, ground).samples != 0u ? 1u : 0u;
    if (most == 0u) return 0u;
    BumpCounter* pool = (BumpCounter*)(uint64_t(gRes.report) - 16ull);
    uint n = 0u, base = 0u, head = gRes.heads[pixel];
    for (FlatBits bits = FlatBits(draws, p); bits.more() && n < most;) {
        const Flat f = flatAt(bits.next(), p, ground);
        if (f.samples == 0u) continue;
        if (n % kFlatNodes == 0u) {
            const uint take = min(most - n, kFlatNodes);
            base = bumpTakeGuarded(pool, 8u * take);
            if (bumpRefused(base)) {  // the frame is drawn again with a pool for all of them
                bumpRest(pool, 8u * (most - n - take));
                break;
            }
        }
        const float4 v = flatLight(f);
        uint* w = gRes.nodes + base + 8u * (n % kFlatNodes);
        w[0] = head, w[1] = asuint(f.z.x), w[2] = asuint(f.z.y), w[3] = asuint(f.z.z);
        w[4] = f.draw << 16, w[5] = packHalf2(v.r, v.g), w[6] = packHalf2(v.b, v.a), w[7] = all(v == 0.0) ? 0u : f.samples;
        head = base / 8u + n % kFlatNodes + 1u;
        ++n;
    }
    gRes.heads[pixel] = head;
    return n;
}
