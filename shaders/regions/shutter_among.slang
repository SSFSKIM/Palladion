// A pixel's light through the shutter where cards read as pictures (view3d/moment_cards.slang) lie before and behind what
// the views show. Included by shutter.slang, whose lookup it uses.
//
// What the views show at an instant is up to three *parts*, each with its place among the pixel's cards: a transparent
// layer, and what is solid under it, which about an edge is two things. They are found first, and then the pixel's cards
// are gone through once, from the nearest, each at all of its moments. As cards mostly lie wholly before all of the views or
// wholly behind it, that is nearly always one part, the light that the views would show without cards.
#if !defined(GIVEN) && !defined(POSED)  // such a frame's cards are all in its views

// Where a part lies among the pixel's cards. Where none leans that is the next one behind it, or `until` where there is none
// that is seen. Where some do it is the part's rank with the bits of those that lean behind it, as the cards' order is that
// of what lies over one another, and says nothing of a floor and what is seen above its horizon: a part is laid down before
// the first card behind it that has something at the pixel, moment by moment. What no card of the pixel lies between has
// one number either way, and what lies nearer no higher one.
struct CardPlaces {
    Cards* cards;
    uint* at;
    uint2 pixel;
    uint words, until;
    bool still;
    __init(Cards* all_, uint2 of, CardWord tile) {
        cards = all_, pixel = of;
        at = cards->bins + cards->stride() * (pixel.y / 8u * ((cards->size.x + 7u) / 8u) + pixel.x / 8u);
        words = cards->words, until = tile.until(), still = tile.still();
    }
    bool has(uint k) { return (at[words == 1u ? 0u : 1u + k / 32u] >> (k & 31u) & 1u) != 0u; }
    bool shows(uint k, float t) {
        CardReader card = CardReader(cards, k);
        return card.time(cards, pixel, still ? 0.5 : t, still).a > 0.0;
    }
    // `behind`: of the cards that lean those behind it. The number is how many of the pixel's cards lie before it, or as above.
    uint number(uint rank, uint behind) {
        if (!kMayLean) return next(rank);
        const uint last = min(rank, until);
        uint n = 0u;
        if (words == 1u) n = countbits(at[0] & below(last));
        else
            [loop] for (uint top = at[0]; top != 0u; top &= top - 1u) {
                const uint word = firstbitlow(top);
                if (32u * word >= last) break;
                n += countbits(at[1u + word] & below(last - 32u * word));
            }
        [loop] for (uint j = 0; j < cards->leaningCount; ++j) {
            const uint own = cards->leaning[j].card;
            if (own < until && has(own)) n += ((behind >> j & 1u) == 0u ? 1u : 0u) - (own < last ? 1u : 0u);
        }
        return n;
    }
    static uint below(uint n) { return n < 32u ? (1u << n) - 1u : ~0u; }
    static uint key(uint rank, uint behind, uint number) { return kMayLean ? rank | behind << kRankBits : number; }
    // Whether card `k`, which has something here, lies behind a part with that key.
    bool under(uint k, uint key) {
        if (!kMayLean) return key <= k;
        const uint own = cards->of[k].leans;
        return own != 0u ? (key >> kRankBits >> (own - 1u) & 1u) != 0u : k >= (key & kRankMask);
    }
    // For what stands still with all its cards: the next card behind it that shows at `t`.
    uint of(uint rank, uint behind, float t) {
        uint k = next(rank);
        if (!kMayLean) return k;
        [loop] while (k < until && (cards->of[k].leans != 0u || !shows(k, t))) k = next(k + 1u);
        [loop] for (uint left = behind; left != 0u; left &= left - 1u) {
            const uint own = cards->leaning[firstbitlow(left)].card;
            if (own < k && has(own) && shows(own, t)) k = own;
        }
        return k;
    }
    uint next(uint rank) {
        if (rank >= until) return until;
        const uint word = rank / 32u, from = ~0u << (rank & 31u);
        if (words == 1u) {
            const uint left = at[0] & from;
            return left == 0u ? until : min(firstbitlow(left), until);
        }
        const uint top = at[0];
        if ((top >> word & 1u) != 0u) {
            const uint left = at[1u + word] & from;
            if (left != 0u) return min(32u * word + firstbitlow(left), until);
        }
        const uint next = word == 31u ? 0u : top & ~0u << (word + 1u);
        if (next == 0u) return until;
        const uint k = firstbitlow(next);
        return min(32u * k + firstbitlow(at[1u + k]), until);
    }
};
#ifndef THREADS
// Light, with its own share of the pixel in it, and how much of what lies behind goes on.
struct Part {
    float4 ow;
    float3 s;
    float left;
    uint4 packed() { return uint4(packHalf2(ow.x, ow.y), packHalf2(ow.z, ow.w), packHalf2(s.x, s.y), packHalf2(s.z, left)); }
    __init(float4 of, float3 display, float goes) { ow = of, s = display, left = goes; }
    __init(uint4 p) {
        const float2 last = unpackHalf2(p.w);
        ow = float4(unpackHalf2(p.x), unpackHalf2(p.y)), s = float3(unpackHalf2(p.z), last.x), left = last.y;
    }
};
static const uint kParts = 3u;
struct CardParts {
    uint first;              // the ones before it are not there
    uint place[kParts];      // CardPlaces.key, the nearest first
    uint4 of[kParts];
};
// One of the two things about an edge.
struct Side {
    float4 ow, low, high;
    float3 s, lowS, highS;
    float share, goes;  // of the read's weights; and of those, what the layer over it lets through
    bool about;         // whether one of the four pixels about the place has it
    __init() { ow = float4(0), low = float4(1e30), high = float4(0), s = float3(0), lowS = float3(1e30), highS = float3(0), share = 0.0, goes = 0.0, about = false; }
    // `a` and `b`: a part `of` a texel, times that.
    [mutating] void add(float w, float of, float through, float4 a, float3 b, bool near) {
        if (of <= 0.0) return;
        ow += w * through * a, s += w * through * b;
        share += w * of, goes += w * of * through;
        about = about || near;
        low = min(low, a / of), high = max(high, a / of), lowS = min(lowS, b / of), highS = max(highS, b / of);
    }
    float4 colour() { return goes > 1e-3 ? clamp(ow / goes, low, high) : float4(0); }
    float3 display() { return goes > 1e-3 ? clamp(s / goes, lowS, highS) : float3(0); }
};
void partsOf(Found found, uint v, CardPlaces places, out CardParts to) {
    const ViewRef r = g.views[v];
    const CardsRef::View among = cardsRef()->views[v];
    const DescriptorHandle<Texture2D<uint>> leaningBehind = cardsRef()->behind[v].of;
    Cards* cards = cardsOf();
    const Cubic q = cubicAt(found.at);
    float near = found.near;
    if (found.over == Over.Own)
        for (uint j = 0; j < 4u; ++j) near = max(near, solidNear(r, texel(q, 5u + (j & 1u) + 4u * (j >> 1u))));
    // For each pixel of the read the places of its two things, and how many of its samples have the nearer one, as its ranks.
    uint pixels[16];
    uint2 both[16];  // and the keys of the two
    uint2 last = uint2(~0u), keys = uint2(0u);
    uint its = 0u;
    uint low = ~0u, high = 0u, keyLow = 0u, keyHigh = 0u;
    float front = found.over == Over.Found ? near : 0.0;
    float2 there = found.sheet;
    for (uint j = 0; j < 16u; ++j) {
        pixels[j] = ~0u;
        if (abs(weight(q, j)) < 1.0 / 1024.0) continue;
        const int3 on = texel(q, j);
        uint2 kept = uint2(among.ranks.Load(on), 0u);
        // Where the second view wasn't drawn it has none of the four samples, and nothing was kept of what leans.
        if (kMayLean && kept.x >> 2u * kRankBits != 0u) kept.y = leaningBehind.Load(on);
        if (any(kept != last)) {
            last = kept;
            const uint one = kept.x & kRankMask, two = kept.x >> kRankBits & kRankMask, a = kept.y & 0xffffu, b = kept.y >> 16u;
            const uint first = places.number(one, a), second = one == two && a == b ? first : places.number(two, b);
            its = first | second << kRankBits | kept.x >> 2u * kRankBits << 2u * kRankBits;
            keys = uint2(places.key(one, a, first), places.key(two, b, second));
        }
        pixels[j] = its, both[j] = keys;
        // The others only sharpen the read: they go with the one of these that is nearest among the cards.
        if (innermost(j)) {
            const uint one = its & kRankMask, two = its >> kRankBits & kRankMask;
            if (one < low) low = one, keyLow = keys.x;
            if (two < low) low = two, keyLow = keys.y;
            if (one >= high) high = one, keyHigh = keys.x;
            if (two >= high) high = two, keyHigh = keys.y;
        }
        if (found.over != Over.Own) continue;
        const float sheetAt = r.near1.Load(on).x;
        if (sheetAt > front && sheetAt < near) front = sheetAt, there = float2(on.xy) + 0.5;
    }
    uint sheet = low, keySheet = keyLow;
    if (front > 0.0) {
        const uint of = found.over == Over.Found ? found.seen : min(v, 1u);
        const uint rank = cardRankOf(cards, of, front), behind = cardsBehind(cards, of, there - 0.5, cardDepthOf(cards, of, front));
        sheet = places.number(rank, behind), keySheet = places.key(rank, behind, sheet);
        if (sheet > high) sheet = high, keySheet = keyHigh;
    }
    to.first = 2u;
    to.place[0] = keySheet, to.place[1] = keyLow, to.place[2] = keyHigh;
    to.of[0] = uint4(0u), to.of[1] = uint4(0u);
    if (sheet == low && low == high) {  // nearly everywhere
        const Source from = sourceOf(r, found.at, found.over, found.layer, found.near, kNowhere);
        float4 c;
        float3 d = float3(0);
#ifdef NO_LIGHT
        float all_;
        c = float4(shownOf<true>(from, found.at, float2(0), {Take.All, float2(0), 0.0}, all_), 0);
#else
        float across, down;
        bool shows, bare;
        readAt<true>(from, found.at, c, d, across, down, shows, bare);
#endif
        to.of[2] = Part(c, d, 0.0).packed();
        return;
    }
    // The layer may lie behind a card that the nearer thing at an edge is before. Then it is over the farther one alone.
    const bool between = sheet > low;
    // Of more than two things about an edge those are one that the fewest cards lie between.
    Side sides[2] = {Side(), Side()};
    uint second = high, keySecond = keyHigh;
    float4 over = float4(0), most = float4(0);
    float3 overS = float3(0), mostS = float3(0);
    for (uint j = 0; j < 16u; ++j) {
        if (pixels[j] == ~0u) continue;
        const uint one = pixels[j] & kRankMask, two = pixels[j] >> kRankBits & kRankMask;
        const int3 on = texel(q, j);
        const float w = weight(q, j);
        const bool about = innermost(j);
        float4 a = r.ow.Load(on);
        float3 b = float3(0);
        if (!oneLight()) b = r.s.Load(on).xyz;
        apart(a, b);
        Layer layer = found.layer;
        bool covered = found.over == Over.Found && solidNear(r, on) <= near;
        if (found.over == Over.Own) {
            const float its = r.near1.Load(on).x;
            covered = its > 0.0 && its < near;
            if (covered) {
                float4 display = float4(0);
                if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(on);
                layer = layerOf(r.glass.Load(on), display);
            }
        }
        const float through = covered ? layer.through : 1.0;
        const uint placeOne = clamp(one, low, high), placeTwo = clamp(two, low, high);
        const uint k1 = placeOne - low < high - placeOne || low == high ? 0u : 1u, k2 = placeTwo - low < high - placeTwo || low == high ? 0u : 1u;
        if (about && k1 == 1u && placeOne < second) second = placeOne, keySecond = both[j].x;
        if (about && k2 == 1u && placeTwo < second) second = placeTwo, keySecond = both[j].y;
        const float share = one != two ? 0.25 * float(pixels[j] >> 2u * kRankBits) : 0.0;
        if (covered) {
            const float under = between ? (k1 == 1u ? share : 0.0) + (k2 == 1u ? 1.0 - share : 0.0) : 1.0;
            over += w * under * layer.ow, overS += w * under * layer.s;
            if (under > 0.0) most = max(most, layer.ow), mostS = max(mostS, layer.s);
        }
        if (share != 0.0) {
            const float4 f = among.front.Load(on);
            const float4 its = f.w > 0.0 ? float4(0, 0, 0, share) : float4(f.xyz, 0);
            const float3 itsS = f.w > 0.0 ? f.xyz : float3(0);
            sides[k1].add(w, share, between && k1 == 0u ? 1.0 : through, its, itsS, about);
            a = max(a - its, float4(0)), b = max(b - itsS, float3(0));
        }
        sides[k2].add(w, 1.0 - share, between && k2 == 0u ? 1.0 : through, a, b, about);
    }
    // The nearer one's part of the pixel, of what the layer lets through.
    float share = saturate(sides[0].goes / max(sides[0].goes + sides[1].goes, 1e-3));
    if (!sides[1].about) share = 1.0;
    else if (!sides[0].about) share = 0.0;
    const float goes = saturate(sides[0].goes + sides[1].goes);
    if (low != high) to.place[2] = keySecond;
    if (between) {
        const float far = max(sides[1].share, 1e-3), its = saturate(sides[0].share / max(sides[0].share + sides[1].share, 1e-3));
        share = sides[1].about ? sides[0].about ? its : 0.0 : 1.0;
        to.first = 0u, to.place[0] = keyLow, to.place[1] = sheet < second ? keySheet : keySecond;
        to.of[0] = Part(share * sides[0].colour(), share * sides[0].display(), 1.0 - share).packed();
        to.of[1] = Part(clamp(over / far, float4(0), most), clamp(overS / far, float3(0), mostS), saturate(sides[1].goes / far)).packed();
        to.of[2] = Part(sides[1].colour(), sides[1].display(), 0.0).packed();
        return;
    }
    if (share < 1.0) to.of[2] = Part(sides[1].colour(), sides[1].display(), 0.0).packed();
    if (share > 0.0) {
        to.first = 1u;
        to.of[1] = Part(share * sides[0].colour(), share * sides[0].display(), 1.0 - share).packed();
    }
    if (front > 0.0) {
        to.first = 0u;
        to.of[0] = Part(clamp(over, float4(0), most), clamp(overS, float3(0), mostS), goes).packed();
        if (share == 0.0) to.of[1] = Part(float4(0), float3(0), 1.0).packed();
    }
    if (share == 1.0) to.of[2] = uint4(0u);
}

// What is seen in the exposure or in each step, of the moments' lights (place_picture.slang: each with its own C). One light for
// all four of the pixel's places.
interface ILight { [mutating] void add(uint step, Parts of, float share); }
#ifdef NO_LIGHT
struct MeanLight : ILight {
    float3 all;
    [mutating] void add(uint step, Parts of, float share) { all += share * of.ow.xyz; }
};
struct LightOfSteps : ILight {
    float3 at[kOverlays];
    [mutating] void add(uint step, Parts of, float share) { at[step] += share * float(kOverlays) * of.ow.xyz; }
};
#else
struct MeanLight : ILight {
    Parts all;
    [mutating] void add(uint step, Parts of, float share) { gather(all, of, share); }
};
struct LightOfSteps : ILight {
    Parts at[kOverlays];
    [mutating] void add(uint step, Parts of, float share) { gather(at[step], of, share * float(kOverlays)); }
};
#endif
// The light of each of `steps` equal parts of the shutter. `moved` becomes true where something of the views moves here.
// False: both views hide what is here at some moment (never with `again`).
bool alongCards<let again : bool, L : ILight>(uint tile, uint2 xy, uint steps, inout bool moved, inout L light) {
    Cards* cards = cardsOf();
    const CardWord word = CardWord(cards->tiles[tile]);
    const uint2 pixel = xy - g.p->margin;
    const float2 at = float2(xy) + 0.5;
    const bool one = onlyFirst(tile) || g.p->views < 2u, still = word.still();
    // How often the views are looked up, and how often the cards are asked: eight moments at once, each such run all along
    // the shutter. What the views show at up to eight instants is kept for all runs.
    uint looks = one ? instants(0u, tile) : 2u * max(instants(0u, tile), instants(1u, tile));
    looks = looks <= 1u ? 1u : (looks + steps - 1u) / steps * steps;
    if (looks > 1u && looks < kMoments) looks = 2u << firstbithigh(looks - 1u);  // each for as many of the moments
    uint n = max(looks, steps > 1u ? steps : 1u);
    if (word.word != 0u) n = max(n, word.moments());
    if (n > kMoments) n = (n + kMoments - 1u) / kMoments * kMoments;
    const uint each = min(n, kMoments), runs = n / each;
    const bool once = looks <= kMoments;
    const CardPlaces places = CardPlaces(cards, pixel, word);
    CardParts parts[kMoments];
    bool hidden = false;
    for (uint run = 0; run < runs; ++run) {
        if (!once || run == 0u) {
            const uint count = once ? looks : each;
            [loop] for (uint k = 0; k < (one ? 1u : 2u); ++k) {
                Starts starts = startsOf<AMONG_CARDS>(k, tile, xy);
                for (uint i = 0; i < count; ++i) {
                    const float t = once ? (float(i) + 0.5) / float(looks) : (float(i * runs + run) + 0.5) / float(n);
                    if (!one && (t <= 0.5 ? 0u : 1u) != k) continue;
                    Found found;
                    if (!findAt<AMONG_CARDS, again>(k, tile, at, t, starts, moved, found)) {
                        hidden = true;
                        continue;
                    }
                    [loop] for (uint v = 0; v < (again ? 3u : 2u); ++v)
                        if (v == found.v) partsOf(found, v, places, parts[i]);
                }
            }
        }
        if (hidden) continue;  // the rest are gone through for the tiles that they open
        float left[kMoments];
        float4 seen[kMoments];
        float3 seenS[kMoments];
        uint next[kMoments], from[kMoments], step[kMoments];
        for (uint i = 0; i < each; ++i) {
            const float t = (float(i * runs + run) + 0.5) / float(n);
            seen[i] = float4(0), seenS[i] = float3(0);
            left[i] = 1.0, from[i] = once ? min(uint(t * float(looks)), looks - 1u) : i, step[i] = min(uint(t * float(steps)), steps - 1u);
            next[i] = parts[from[i]].first;
        }
        CardBits bits = CardBits(cards, pixel);
        bool ends = word.word == 0u;
        [loop] while (true) {
            // The next card, and before it what of the views lies there; after the last card all that is left.
            uint k = kRankMask;
            if (!ends && bits.more()) {
                k = bits.next();
                if (k >= word.until()) k = kRankMask;
            }
            ends = k == kRankMask;
            CardReader card = CardReader(cards, ends ? 0u : k);
            bool open = false;
            float4 v = float4(0);
            for (uint i = 0; i < each; ++i) {
                const bool asks = !ends && left[i] > 1.0 / 1024.0;
                if (kMayLean && asks) {
                    if (!still || !open) v = card.time(cards, pixel, still ? 0.5 : (float(i * runs + run) + 0.5) / float(n), still);
                    open = true;
                    if (v.a == 0.0) continue;  // nothing lies behind it here
                }
                [loop] while (next[i] < kParts && (ends || places.under(k, parts[from[i]].place[next[i]]))) {
                    const Part part = Part(parts[from[i]].of[next[i]]);
                    seen[i] += left[i] * part.ow, seenS[i] += left[i] * part.s;
                    left[i] *= part.left;
                    ++next[i];
                }
                if (ends || left[i] <= 1.0 / 1024.0) continue;
                if (!kMayLean) {
                    if (!still || !open) v = card.time(cards, pixel, still ? 0.5 : (float(i * runs + run) + 0.5) / float(n), still);
                    open = true;
                }
                seen[i].xyz += left[i] * v.rgb;
                left[i] *= 1.0 - v.a;
            }
            if (ends || !open) break;
        }
        for (uint i = 0; i < each; ++i) light.add(step[i], placeWith(seen[i], seenS[i]), 1.0 / float(n));
    }
    return !hidden;
}
#endif
#else
#ifdef NO_LIGHT
struct MeanLight { float3 all; };
struct LightOfSteps { float3 at[kOverlays]; };
#else
struct MeanLight { Parts all; };
struct LightOfSteps { Parts at[kOverlays]; };
#endif
bool alongCards<let again : bool, L>(uint tile, uint2 xy, uint steps, inout bool moved, inout L light) { return true; }
#endif
