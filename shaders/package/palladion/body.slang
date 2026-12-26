// What a kernel that walks through a body (a cloud, a gas, an author's shader in space) leaves for whoever asks what of it
// lies before a thing: how its cover and its light have grown at eight places along each line of sight. A distance is along
// the view, as the air's (air.slang); light is scene light, exposed, with what the body itself covers of it counted in.
//
// Its product (view3d/bodies.h, kBodiesForm) is a picture `whole` of a texel for every so many pixels a side, light and cover at
// the end; and `places`: a word for each 8 x 8 texels of it, row by row, which tile record they have, and from the next 32
// bytes on the records of those that were walked, 32 bytes a texel. A texel without light and cover has no record that
// anyone reads, so whoever walks sets `whole` to nothing around what it walks, for the mix of the four nearest.
#pragma once
static const uint BODY_SIDE = 8u, BODY_RECORD = 8u;  // texels; words
static const uint BODY_INNER = 6u;                   // the places between the first, where it begins, and the last, its end

// Distances from `least` on, by their logarithm in 16 bits, `per` octaves each.
struct BodyRange {
    float least, per;
    uint code(float s) { return uint(clamp(log2(max(s, least) / least) / per, 0.0, 65535.0) + 0.5); }
    float at(uint code) { return least * exp2(per * float(code)); }
};
uint bodyRecords(uint tiles) { return (tiles + 7u) & ~7u; }  // the word where the records begin

// Of a line of sight through a body: what has been met by the distance `at`.
struct BodyPlace {
    float at;
    float4 grown;  // the light so far, and the cover
};

// ---- reading ----

// How the light and the cover have grown a share t of the way from one place to the next: as through an even mist.
float bodyGrown(float coverA, float coverB, float t) {
    const float a = max(1.0 - coverA, 1e-5), b = max(1.0 - coverB, 1e-5), ratio = b / a;
    return ratio < 0.999 ? (1.0 - pow(ratio, t)) / (1.0 - ratio) : t;
}
float4 bodyShares(uint low, uint high) {
    const float3 root = float3(uint3(low >> 17, low >> 24, low >> 31 | high << 1) & uint3(127u, 127u, 63u)) / float3(127.0, 127.0, 63.0);
    return float4(root * root, float(low >> 10 & 127u) / 127.0);
}
// The record's six inner places have 37 bits each: 10 for the share of the way, 7 for the cover's, 7, 7 and 6 for the
// roots of the light's.
void bodyBits(uint* r, out uint low[BODY_INNER], out uint high[BODY_INNER]) {
    const uint4 a = ((uint4*)r)[0], b = ((uint4*)r)[1];
    const uint w[8] = {a.x, a.y, a.z, a.w, b.x, b.y, b.z, b.w};
    [ForceUnroll] for (uint k = 0u; k < BODY_INNER; ++k) {
        const uint by = 5u * k;
        low[k] = k == 0u ? w[1] : w[k + 1u] >> by | w[k + 2u] << ((32u - by) & 31u);
        high[k] = w[k + 2u] >> by & 31u;
    }
}
// What a texel has met of it by the share x of its way, in 1023rds.
float4 bodyGrownBy(uint low[BODY_INNER], uint high[BODY_INNER], float4 end, float x) {
    uint2 before = uint2(0u), after = uint2(~0u);
    [ForceUnroll] for (uint k = 0u; k < BODY_INNER; ++k)
        if (float(low[k] & 1023u) <= x) before = uint2(low[k], high[k]);
    [ForceUnroll] for (uint k = BODY_INNER; k-- > 0u;)
        if (float(low[k] & 1023u) > x) after = uint2(low[k], high[k]);
    const float4 a = bodyShares(before.x, before.y) * end, b = bodyShares(after.x, after.y) * end;
    const float from = float(before.x & 1023u), to = float(after.x & 1023u);
    return lerp(a, b, bodyGrown(a.a, b.a, saturate((x - from) / max(to - from, 1.0))));
}
// What a texel has met of it by the distance s.
float4 bodyBefore(uint* r, float4 end, BodyRange range, float s) {
    const float first = range.at(r[0] & 0xffffu), last = range.at(r[0] >> 16);
    if (s >= last) return end;
    if (s <= first) return float4(0);
    uint low[BODY_INNER], high[BODY_INNER];
    bodyBits(r, low, high);
    return bodyGrownBy(low, high, end, 1023.0 * (s - first) / (last - first));
}
// How much of it is seen, cover and light together: a glow covers nothing, and black smoke sends nothing.
float bodySeen(float4 grown) { return grown.r + grown.g + grown.b + grown.a; }
// Where a texel has met this much of what is seen of it.
float bodyReach(uint* r, float4 end, BodyRange range, float share) {
    const float first = range.at(r[0] & 0xffffu), last = range.at(r[0] >> 16);
    const float all = bodySeen(end);
    if (share >= all) return last;
    uint low[BODY_INNER], high[BODY_INNER];
    bodyBits(r, low, high);
    float2 before = float2(0.0), after = float2(1023.0, all);
    [ForceUnroll] for (uint k = BODY_INNER; k-- > 0u;) {
        const float4 so = bodyShares(low[k], high[k]) * end;
        const float2 here = float2(float(low[k] & 1023u), bodySeen(so));
        if (here.y > share) after = here;
    }
    [ForceUnroll] for (uint k = 0u; k < BODY_INNER; ++k) {
        const float4 so = bodyShares(low[k], high[k]) * end;
        const float2 here = float2(float(low[k] & 1023u), bodySeen(so));
        if (here.y <= share) before = here;
    }
    return lerp(first, last, lerp(before.x, after.x, saturate((share - before.y) / max(after.y - before.y, 1e-20))) / 1023.0);
}

// A body's product as a view reaches it: the last words of its table (view.cpp, put_table).
struct BodyAt {
    uint* places;
    DescriptorHandle<Texture2D<float4>> whole;
};
// The texels nearest a place of the picture, in px.
struct BodyTexels {
    BodyAt body;
    float scale;   // texels a pixel
    uint across;   // tiles in a row
    uint tiles;
    int2 last;     // the last texel
    BodyRange range;
    float far;     // where all of it ends
    uint* record(int2 p) {
        const uint2 t = uint2(p) / BODY_SIDE, i = uint2(p) % BODY_SIDE;
        return body.places + bodyRecords(tiles) + (body.places[t.y * across + t.x] * (BODY_SIDE * BODY_SIDE) + i.y * BODY_SIDE + i.x) * BODY_RECORD;
    }
    float4 before(float2 place, float s) {
        const float2 u = place * scale - 0.5, f = u - floor(u);
        const int2 first = int2(floor(u));
        const float4 share = float4((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
        float4 sum = float4(0);
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
            const int2 p = clamp(first + int2(k & 1u, k >> 1), int2(0), last);
            float4 grown = body.whole.Load(int3(p, 0));
            if (s < far && any(grown > 0.0)) grown = bodyBefore(record(p), grown, range, s);
            sum += share[k] * grown;
        }
        return sum;
    }
    // The same by two distances, `a` before `b`, or by the second alone where `a` is not above 0; and by one texel, the `by` of the
    // way between those that lie nearest: 0 and 1 are they themselves, and many with their `by` spread evenly are their mix.
    void between(float2 place, float2 by, float a, float b, out float4 first, out float4 second) {
        const int2 p = clamp(int2(floor(place * scale - 0.5 + by)), int2(0), last);
        const float4 end = body.whole.Load(int3(p, 0));
        first = second = float4(0);
        if (!any(end > 0.0)) return;
        uint* r = record(p);
        const float from = range.at(r[0] & 0xffffu), to = range.at(r[0] >> 16);
        first = a >= to ? end : float4(0), second = b >= to ? end : float4(0);
        const bool2 within = float2(a, b) > max(from, 0.0) && float2(a, b) < to;
        if (!any(within)) return;
        uint low[BODY_INNER], high[BODY_INNER];
        bodyBits(r, low, high);
        const float per = 1023.0 / (to - from);
        if (within.x) first = bodyGrownBy(low, high, end, (a - from) * per);
        if (within.y) second = bodyGrownBy(low, high, end, (b - from) * per);
    }
    // How much of it is seen there in all, by the nearest texel.
    float seen(float2 place) { return bodySeen(whole(clamp(int2(floor(place * scale)), int2(0), last))); }
    float4 whole(int2 p) { return body.whole.Load(int3(p, 0)); }
    // Two distances with so much of what is seen of it before them (air.slang's two places). By the nearest texel.
    float2 around(float2 place, float2 share) {
        const int2 p = clamp(int2(floor(place * scale)), int2(0), last);
        const float4 end = body.whole.Load(int3(p, 0));
        if (!any(end > 0.0)) return float2(far);
        uint* r = record(p);
        return float2(bodyReach(r, end, range, share.x), bodyReach(r, end, range, share.y));
    }
};

// ---- walking ----

// How the body grows is told step by step, and the places are kept where the way between their neighbours misses the most.
// `N`: how many are in hand, more than the eight that are written; ten or twelve.
struct BodyWalk<let N : int> {
    BodyPlace place[N];
    float2 lost[N];  // of each but the first and the last: how much the way between its neighbours misses, of light and of cover
    uint count;
    [mutating] void begin(float s) {
        count = 1u;
        [ForceUnroll] for (int k = 0; k < N; ++k) place[k].at = s, place[k].grown = float4(0), lost[k] = float2(0.0);
    }
    // How far the way from a to c misses b: light by its root, since the eye sees dark differences first; and by how long that
    // way is.
    static float2 missed(BodyPlace a, BodyPlace b, BodyPlace c) {
        const float way = max(c.at - a.at, 1e-9);
        const float4 between = lerp(a.grown, c.grown, bodyGrown(a.grown.a, c.grown.a, (b.at - a.at) / way));
        const float3 light = abs(sqrt(b.grown.rgb) - sqrt(max(between.rgb, 0.0)));
        return float2(max(light.r, max(light.g, light.b)), abs(b.grown.a - between.a)) * sqrt(way);
    }
    // The one that is missed least, of those before `end` that have both neighbours. `all`: the light so far.
    uint least(float4 all, uint end) {
        const float root = 1.0 / sqrt(max(max(all.r, max(all.g, all.b)), 1e-12));
        float by = 1e30;
        uint which = 1u;
        [ForceUnroll] for (int k = 1; k < N; ++k) {
            const float of = max(lost[k].x * root, lost[k].y);
            if (uint(k) < end && of < by) by = of, which = uint(k);
        }
        return which;
    }
    // Takes it away. The two that were beside it are asked again, once those in hand are `count`.
    [mutating] void take(uint which) {
        [ForceUnroll] for (int k = 1; k < N - 1; ++k)
            if (uint(k) >= which) place[k] = place[k + 1], lost[k] = lost[k + 1];
    }
    [mutating] void ask(uint which) {
        BodyPlace of[4] = {place[0], place[0], place[0], place[0]};
        [ForceUnroll] for (int k = 0; k < N; ++k)
            [ForceUnroll] for (int j = 0; j < 4; ++j)
                if (uint(k + 2) == which + uint(j)) of[j] = place[k];
        const float2 left = missed(of[0], of[1], of[2]), right = missed(of[1], of[2], of[3]);
        [ForceUnroll] for (int k = 1; k < N - 1; ++k) {
            if (uint(k + 1) == which) lost[k] = left;
            if (uint(k) == which) lost[k] = right;
        }
    }
    // By the distance s, which grows from call to call, so much has been met.
    [mutating] void met(float s, float4 grown) {
        const BodyPlace now = {s, grown};
        BodyPlace last = place[0], other = place[0];
        [ForceUnroll] for (int k = 1; k < N; ++k)
            if (uint(k) + 1u == count) last = place[k], other = place[k - 1];
        const float2 by = missed(other, last, now);
        [ForceUnroll] for (int k = 1; k < N; ++k)
            if (uint(k) + 1u == count) lost[k] = by;
        const bool full = count == uint(N);
        uint which = 0u;
        if (full) which = least(grown, uint(N)), take(which), --count;
        [ForceUnroll] for (int k = 1; k < N; ++k)
            if (uint(k) == count) place[k] = now;
        ++count;
        if (full) ask(which);
    }
    // It has come to `whole` in the end, whoever walked having made something of what it met: each place has its share of that.
    [mutating] void ends(float4 whole) {
        float4 all = float4(0);
        [ForceUnroll] for (int k = 0; k < N; ++k)
            if (uint(k) + 1u == count) all = place[k].grown;
        const float seen = bodySeen(all);
        const bool4 has = all > 1e-5 * seen;
        [ForceUnroll] for (int k = 0; k < N; ++k)
            place[k].grown = whole * select(has, place[k].grown / max(all, 1e-30), bodySeen(place[k].grown) / max(seen, 1e-30));
    }
    // What is written for the texel; and the end's light and cover, for `whole`.
    [mutating] float4 end(BodyRange range, uint* record) {
        float4 all = float4(0);
        float last = place[0].at;
        [ForceUnroll] for (int k = 0; k < N; ++k)
            if (uint(k) + 1u == count) all = place[k].grown, last = place[k].at;
        [ForceUnroll] for (int k = 8; k < N; ++k)
            if (count > 8u) {
                const uint which = least(all, count - 1u);
                take(which), --count, ask(which);
            }
        const uint first16 = range.code(place[0].at), last16 = range.code(last);
        const float from = range.at(first16), way = max(range.at(last16) - from, 1e-20);
        uint w[8];
        w[0] = first16 | last16 << 16;
        [ForceUnroll] for (uint k = 1u; k < 8u; ++k) w[k] = 0u;
        uint before = 0u;
        [ForceUnroll] for (uint k = 0u; k < BODY_INNER; ++k) {
            uint low = ~0u, high = 31u;  // at the end, with all of it
            if (k + 2u < count) {
                const BodyPlace p = place[k + 1u];
                const float4 share = saturate(p.grown / max(all, 1e-20));
                const float3 root = sqrt(share.rgb);
                before = max(before, min(uint(saturate((p.at - from) / way) * 1023.0 + 0.5), 1023u));
                const uint3 light = uint3(root * float3(127.0, 127.0, 63.0) + 0.5);
                low = before | uint(share.a * 127.0 + 0.5) << 10 | light.r << 17 | light.g << 24 | light.b << 31;
                high = light.b >> 1;
            }
            const uint by = 5u * k;
            w[k + 1u] |= low << by;
            w[k + 2u] |= (by == 0u ? 0u : low >> ((32u - by) & 31u)) | high << by;
        }
        ((uint4*)record)[0] = uint4(w[0], w[1], w[2], w[3]);
        ((uint4*)record)[1] = uint4(w[4], w[5], w[6], w[7]);
        return all;
    }
};
