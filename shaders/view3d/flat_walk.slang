// What is flat and see-through over a pixel, read by the resolve: the partly covered tiles of cards. sort_cards.slang sets a
// bit for each card in each 8 x 8 pixels that it may show in. A pixel without a list has its flat things folded here, over
// its opaque samples; where it has one they join it.
#pragma once
#include "seen.slang"
#ifdef VIEW_SHEETS  // some cards of the frame stand in light
#include "sheet_lit.slang"
#endif
// A bit for each, in the order of their records. Of more than 32 the first word says which others are not zero.
struct FlatBits {
    uint* at;
    uint top, base, bits;
    __init(CardDraws* d, int2 p) {
        const uint words = d->words;
        at = d->bins + (words > 1u ? words + 1u : words) * (uint(p.y) / 8u * ((gScene.step[0].size.x + 7u) / 8u) + uint(p.x) / 8u);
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
    // The last of them, of some.
    uint last() {
        if (top == 0u) return base + firstbithigh(bits);
        const uint word = firstbithigh(top);
        return 32u * word + firstbithigh(at[1u + word]);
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
    LayerSpot spot;
#if defined(VIEW_AIR) || defined(VIEW_SHEETS)
    int2 pixel;
#endif
#ifdef VIEW_SHEETS
    uint card;
#endif
    float depth(uint s) { return s < 4u ? sampleDepthAt(z.x, z.yz, s) : z.x; }
};
#ifdef VIEW_AIR
static float flatFrom = -1.0, flatTo = 2.0;  // only those whose depth lies between are asked for
#endif
// Its own opaque tiles hold their samples themselves.
Flat flatAt(uint k, int2 p, FlatGround ground) {
    CardPicture* cards = cardPictures(gRes.shaded);
    const CardPicture c = cards[k];
    Flat f;
    f.z = float3(0), f.samples = 0u, f.draw = c.draw, f.spot = cardSpot(gRes.shaded, cards, c, uint2(p));
#if defined(VIEW_AIR) || defined(VIEW_SHEETS)
    f.pixel = p;
#endif
#ifdef VIEW_SHEETS
    f.card = k;
#endif
    if ((f.spot.word & 7u) == LAYER_EMPTY) return f;
    f.z = c.depthThere(float2(p) + 0.5);
#ifdef VIEW_AIR
    if (!(f.z.x >= flatFrom && f.z.x < flatTo)) return f;
#endif
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float at = f.depth(s);
        if (!(at >= 0.0 && at <= 1.0)) continue;  // nearer or farther than the camera sees
        if (ground.id[s] == 0u || (ground.id[s] != c.id && (at > ground.depth[s] || (at == ground.depth[s] && c.draw > drawOf(gRes.shaded, ground.id[s]))))) f.samples |= 1u << s;
    }
    return f;
}
// Its light times alpha, display-linear, and its alpha; or of a sheet the scene's light, `sent`.
float4 flatLight(Flat f, out bool sent) {
    float4 v = cardLight(f.spot);
    sent = false;
#ifdef VIEW_SHEETS
    const Sheet sheet = sheetOf(litOf(gRes.shaded), f.card);
    sent = sheet.lit();
    if (sent) return sheetLight(sheet, f.draw, uint2(f.pixel), v);
#endif
#ifdef VIEW_AIR
    AirHead* air = viewAir();
    v.rgb = airOnShown(air, airSum(air, float2(f.pixel) + 0.5, airDistance(air, f.z.x), true, float4(airLean(air, f.z.x, f.z.yz), 0.0, 0.0))).over(v.rgb, v.a);
#endif
    return v;
}

struct FlatFold {
    float3 light[4];
    float left[4];
#ifdef VIEW_SHEETS
    float4 sent[4];  // the scene's light that sheets send, and how much of the sample they are
#endif
    uint open, changed;
    __init() {
        [ForceUnroll] for (uint s = 0; s < 4; ++s) light[s] = float3(0), left[s] = 1.0;
#ifdef VIEW_SHEETS
        [ForceUnroll] for (uint s = 0; s < 4; ++s) sent[s] = 0.0;
#endif
        open = 15u, changed = 0u;
    }
    [mutating] void under(Flat f, uint samples) {
        const uint m = f.samples & samples & open;
        if (m == 0u) return;
        bool lit;
        const float4 v = flatLight(f, lit);
        if (all(v == 0.0)) return;  // beside its paths, in a tile that they cross
        changed |= m;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            if ((m >> s & 1u) == 0u) continue;
#ifdef VIEW_SHEETS
            if (lit) sent[s] += left[s] * v;
            else
#endif
            light[s] += left[s] * v.rgb;
            left[s] *= 1.0 - v.a;
            if (left[s] <= 0.0) open &= ~(1u << s);
        }
    }
};
static const uint kFlatMost = 8u;
// Whether a card may show there.
bool flatsNear(int2 p) {
    CardDraws* draws = cardDraws(gRes.shaded, cardPictures(gRes.shaded)[0]);
    if (draws->words == 0u) return false;
    FlatBits bits = FlatBits(draws, p);
    return bits.more();
}
// All of them over the pixel's samples. Where their records are not in order they are folded by their depth at the pixel's middle; of equal
// depth the one whose record comes first is in front. The nearest eight are kept in order and folded; where light still comes through,
// the next eight behind them, and so on. Where two of them cross between the samples, or another may be before the one that closes the pixel
// at its middle, each sample has that by itself, by its own depths.
// Whether any shows; `left` is what they let through at each sample.
bool flatsOver(int2 p, inout uint4 words[4], out float4 left) {
    left = 1.0;
    CardDraws* draws = cardDraws(gRes.shaded, cardPictures(gRes.shaded)[0]);
    if (draws->words == 0u) return false;
    FlatBits bits = FlatBits(draws, p);
    if (!bits.more()) return false;
    const FlatGround ground = FlatGround(p);
    FlatFold fold = FlatFold();
    const bool ordered = bits.last() < draws->ordered;
    uint at = 4u, samples = 15u;
    float depth[kFlatMost];
    uint which[kFlatMost];
    uint coming = 0u, last = 0u;  // how many of these are still to come
    float lastDepth = 2.0;
    Flat before;
    bool first = true, behind = true;  // there may be others behind these,
    float slope = 0.0, ninth = -1.0;   // the first of them there, and the most that the depth of any of them gains by a pixel
    bool again = false;                // from the nearest on, at sample `at`
    [loop] for (;;) {  // what one of them shows is long to say, and said in one place
        Flat f;
        if (ordered) {
            if (fold.open == 0u || !bits.more()) break;
            f = flatAt(bits.next(), p, ground);
        } else {
            if (again) samples = 1u << at, coming = 0u, last = 0u, lastDepth = 2.0, first = true, behind = true, again = false;
            if (coming == 0u && behind && (fold.open & samples) != 0u) {
                uint count = 0u;
                slope = 0.0, ninth = -1.0;
                [ForceUnroll] for (uint i = 0; i < kFlatMost; ++i) depth[i] = -1.0, which[i] = 0xFFFFFFFFu;
                FlatBits all = FlatBits(draws, p);
                while (all.more()) {
                    uint k = all.next();
                    const Flat one = flatAt(k, p, ground);
                    float z = one.depth(at);
                    if ((one.samples & samples) == 0u || !(z < lastDepth || (z == lastDepth && k > last))) continue;
                    ++count;
                    slope = max(slope, max(abs(one.z.y), abs(one.z.z)));
                    [ForceUnroll] for (uint i = 0; i < kFlatMost; ++i)
                        if (z > depth[i] || (z == depth[i] && k < which[i])) {
                            const float d = depth[i];
                            const uint w = which[i];
                            depth[i] = z, which[i] = k, z = d, k = w;
                        }
                    ninth = max(ninth, z);
                }
                coming = min(count, kFlatMost), behind = count > kFlatMost;
            }
            if (coming == 0u || (fold.open & samples) == 0u) {
                if (at >= 3u) break;
                again = true, ++at;
                continue;
            }
            f = flatAt(which[0], p, ground);
            if (at == 4u && !first) {
                [ForceUnroll] for (uint s = 0; s < 4; ++s) again = again || f.depth(s) > before.depth(s) || (f.depth(s) == before.depth(s) && which[0] < last);
                if (again) {
                    fold = FlatFold(), at = 0u;
                    continue;
                }
            }
            before = f, first = false, lastDepth = depth[0], last = which[0], --coming;
            [ForceUnroll] for (uint i = 1; i < kFlatMost; ++i) depth[i - 1u] = depth[i], which[i - 1u] = which[i];
        }
        fold.under(f, samples);
        // What closes the pixel at its middle must be before the others at the samples too. Each plane gains or loses at most half the
        // greatest slope there (the offsets of a sample add up to half a pixel).
        if (!ordered && at == 4u && fold.open == 0u && (coming != 0u || behind) && slope != 0.0 && lastDepth <= (coming != 0u ? depth[0] : ninth) + slope)
            fold = FlatFold(), at = 0u, again = true;
    }
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        if ((fold.changed >> s & 1u) == 0u) continue;
        const uint4 w = words[s];
        const float4 ow = float4(unpackHalf2(w.x), unpackHalf2(w.y));
        const float2 last = unpackHalf2(w.w);
        float3 l = float3(unpackHalf2(w.z), last.x);
        float sent = last.y;
        const float through = fold.left[s];
        left[s] = through;
        const float3 o = fold.light[s] + through * ow.rgb;
        float weight = through * ow.w;
#ifdef VIEW_SHEETS
        weight += fold.sent[s].a;
#endif
        overItsOwn(l, sent, ow, float4(o, weight));
        float3 r = through * l;
        float glows = through * through * sent;
#ifdef VIEW_SHEETS
        glows += fold.sent[s].a * through * sent;  // a lit sheet leaves it its cover (stackOver)
        r += fold.sent[s].rgb;
        if (sent > 0.0) glows += weight * lightLuminance(fold.sent[s].rgb);  // as filmOver has it
#endif
        words[s] = uint4(packHalf2(o.r, o.g), packHalf2(o.b, weight), packHalf2(r.r, r.g), packHalf2(r.b, glows));
    }
    return fold.changed != 0u;
}
// Where the pixel has a list they join it, in any order: how many links they add. They take the places that are left
// (fragments.slang), and what is over takes nodes, eight at a time
// (abi.h's kFlatNodes); their counter lies before the report, and a negative step from a pointer reaches other memory on
// an L4, so its address is worked out in 64 bits.
static const uint kFlatNodes = 8u;
uint flatsJoin(int2 p, uint cell, uint links) {
    CardDraws* draws = cardDraws(gRes.shaded, cardPictures(gRes.shaded)[0]);
    if (draws->words == 0u) return 0u;
    FlatBits any = FlatBits(draws, p);
    if (!any.more()) return 0u;
    const FlatGround ground = FlatGround(p);
    uint all = 0u;
    for (FlatBits bits = FlatBits(draws, p); bits.more();) all += flatAt(bits.next(), p, ground).samples != 0u ? 1u : 0u;
    if (all == 0u) return 0u;
    BumpCounter* pool = (BumpCounter*)(uint64_t(gRes.report) - 16ull);
    const uint near = min(all, kNear - min(links, kNear)), far = all - near;
    uint n = 0u, base = 0u, head = gRes.heads[cell];
    for (FlatBits bits = FlatBits(draws, p); bits.more() && n < all;) {
        const Flat f = flatAt(bits.next(), p, ground);
        if (f.samples == 0u) continue;
        uint* to = gRes.nodes + seenNear(p, links + n);
        if (n >= near) {
            const uint k = n - near;
            if (k % kFlatNodes == 0u) {
                const uint take = min(far - k, kFlatNodes);
                base = bumpTakeGuarded(pool, 8u * take);
                if (bumpRefused(base)) {  // the frame is drawn again with a pool for all of them
                    bumpRest(pool, 8u * (far - k - take));
                    break;
                }
            }
            uint* node = seenPool() + base + 8u * (k % kFlatNodes);
            node[0] = head, head = base / 8u + k % kFlatNodes + 1u;
            to = node + 4u;
        }
        // Light that was added to it, beyond its alpha, needs some alpha to be a colour of.
        bool sent;
        const float4 v = flatLight(f, sent);  // which of the two its draw says
        const uint alpha = f2h(max(v.a, max(v.r, max(v.g, v.b)) / 4096.0));
        uint fine, light;
        packCardLight(v.rgb / max(h2f(alpha), 1e-7), fine, light);
        *(uint4*)to = uint4(f.draw << 16 | fine | kCard | f.samples, asuint(f.z.x), alpha << 16, light);
        ++n;
    }
    gRes.heads[cell] = head;
    return n;
}
