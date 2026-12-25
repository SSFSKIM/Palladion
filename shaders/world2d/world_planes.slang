// How engine.world2d lays the pictures of planes among the layers that face the camera (world_layout.h, PLANE_WORDS;
// cpp/scene's planes.h, order_along and lay_down). A plane lies directly behind the first of those, from the back, that is
// nearer than it, which is another place at every pixel; and within a pixel, and behind it across the lens, a share of it lies
// in front of a layer and the rest behind. So it is laid share by share as the layers are gone through from the front: of
// one with alpha g whose share S is laid, all that comes after goes through 1 - S g.
//
// What stands on a plane covers it wherever it shows. At a pixel where the plane comes before its figure, it is there as far as
// the figure isn't, and what is behind both is covered by both. With a the shares of its figures still to come, and m the
// product of 1 - a: the plane's light counts m times, all behind it but those figures' own light goes through 1 - S m g of it,
// and m grows to 1 as they pass.
#pragma once
#include "plane_levels.slang"
#include "world_read.slang"

uint4* planeOf(uint p) { return (uint4*)(g.table + g.planesAt) + PLANE_WORDS / 4 * p; }
// By numbers and not by steps of a pointer, which the compiler makes negative where layers are gone through from the front.
uint layerWord(uint k, uint word) { return *(uint*)(uint64_t(g.table) + 4u * (WORLD_LAYER_WORDS * k + word)); }
float runningNear(uint k) { return asfloat(layerWord(k, WORLD_NEAR)); }
uint standsOn(uint k) { return layerWord(k, WORLD_STANDS); }
float linear(float3 f, float2 q) { return f.x * q.x + f.y * q.y + f.z; }
// How many layers are behind what is `near`: from `low` on, at most `high`.
uint slotAt(float near, uint low, uint high) {
    while (low < high) {
        const uint mid = (low + high) / 2u;
        if (runningNear(mid) > near) high = mid;
        else low = mid + 1u;
    }
    return low;
}
uint* planeProduct(uint4* P) { return (uint*)g.products[P[PLANE_PRODUCT / 4][PLANE_PRODUCT % 4]]; }

static const uint kPlaneCounts = (1u << PLANE_COUNT) - 1u;
uint highOf(uint word) { return (word >> 4) & kPlaneCounts; }
uint lowOf(uint word) { return word >> (4 + PLANE_COUNT); }
// A tile's word of a plane.
uint foundPlane(uint p, uint2 tile) {
    uint4* P = planeOf(p);
    const int2 own = int2(tile) - int2(P[0].xy) / 16;
    if (any(own < 0) || any(uint2(own) >= P[0].zw)) return 0u;
    const uint is = planeProduct(P)[uint(own.y) * P[0].z + uint(own.x)] & 15u;
    if ((is & SEEN_SHOWS) == 0u) return 0u;
    uint low = P[PLANE_SLOT / 4].x, high = low;
    if ((P[PLANE_FLAGS / 4].w & PLANE_IS_LEVEL) == 0u) {
        const float3 far = asfloat(P[PLANE_FAR / 4]).xyz;
        const float4 disc = asfloat(P[PLANE_DISC / 4]);
        const float2 mid = float2(16u * tile) + 7.5f;
        // Over the pixels, and as far again as those reach who see it there.
        const float wide = 7.5f * (abs(far.x) + abs(far.y)), radius = min(abs(linear(disc.xyz, mid)) + 7.5f * (abs(disc.x) + abs(disc.y)), disc.w);
        const float past = length(far.xy) * (radius + 1.0f), t = linear(far, mid);
        low = slotAt(t - wide - past, 0u, g.layers), high = slotAt(t + wide + past, low, g.layers);
    }
    return low << (4 + PLANE_COUNT) | high << 4 | is;
}
// The part of a disc around 0 up to `x` of its radius.
float discUpTo(float x) {
    const float u = clamp(x, -1.0f, 1.0f);
    return 0.5f + (u * sqrt(max(1.0f - u * u, 0.0f)) + asin(u)) * (1.0f / 3.14159265f);
}

static const uint kOpen = 6u;
struct OpenPlane {
    uint which;
    uint word;
    float3 light;
    float3 covers;  // g
    float laid;     // S
    float rest;     // m
    float near;     // 1 / z here,
    float2 slope;   // what it gains by a pixel,
    float2 past;    // and by the radius of the lens
};
// The planes of a tile, laid from the front as the layers are.
struct Planes {
    uint* words;     // foundPlane's
    uint* found;     // the layers'
    uint2 pixel;
    uint before;     // all that may lie in front of so many layers is open, or was
    uint many;
    OpenPlane open[kOpen];

    __init(uint* words_, uint* found_, uint2 pixel_) {
        words = words_, found = found_, pixel = pixel_, before = 0xFFFFFFFFu, many = 0u;
    }
    bool shows(uint k) { return ((found[k / 8u] >> (4u * (k % 8u))) & SEEN_SHOWS) != 0u; }
    // Whether a figure of the plane's may be behind some of it in the tile.
    bool waits(uint p) {
        if ((planeOf(p)[PLANE_FLAGS / 4].w & PLANE_IS_GROUND) == 0u) return false;
        for (uint k = 0u; k < highOf(words[p]); ++k)
            if (standsOn(k) == p + 1u && shows(k)) return true;
        return false;
    }
    // Under all of the tile everything that is behind this many layers is hidden by a plane.
    uint hides() {
        uint most = 0u;
        for (uint p = 0u; p < g.planes; ++p)
            if ((words[p] & SEEN_HIDES) != 0u && lowOf(words[p]) > most && !waits(p)) most = lowOf(words[p]);
        return most;
    }
    // m: of its figures among the first `count` layers.
    float restOf<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(uint p, uint count) {
        float m = 1.0f;
        if ((planeOf(p)[PLANE_FLAGS / 4].w & PLANE_IS_GROUND) == 0u) return m;
        const float2 q = float2(pixel);
        for (uint k = 0u; k < min(count, highOf(words[p])); ++k) {
            if (standsOn(k) != p + 1u || !shows(k)) continue;
            uint4* L = layerOf(k);
            const uint4 head = L[WORLD_FLAGS / 4];
            if ((head.x & WORLD_IS_PLUS) != 0u) continue;
            float a = 0.0f;
            if (SMEARS && (head.x & WORLD_IS_SMEARED) != 0u) {
                const float2 back = gain(L, 0u, q), on = gain(L, 1u, q);
                for (uint i = 0u; i < 16u; ++i) a += (1.0f / 16.0f) * throughLens<TURNS, BLURS, true>(L, head.x, along(q, back, on, (float(i) + 0.5f) / 16.0f)).w;
            } else a = throughLens<TURNS, BLURS, false>(L, head.x, q).w;
            m *= 1.0f - asfloat(head.z) * a;
        }
        return m;
    }
    // What the open planes leave of the light of what comes now; of one that stands on plane `own` - 1, all but that.
    float3 veil(uint own) {
        float3 v = float3(1.0f);
        for (uint i = 0u; i < many; ++i)
            if (open[i].which + 1u != own) v *= 1.0f - (open[i].laid * open[i].rest) * open[i].covers;
        return v;
    }
    [mutating] void begin<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(inout Laid s, uint p, uint count) {
        uint4* P = planeOf(p);
        const uint2 own = pixel - P[0].xy;
        const uint tiles = P[0].z * P[0].w, flags = P[PLANE_FLAGS / 4].w;
        uint2* cell = planeCells(planeProduct(P), P[0].zw) + own.y * 16u * P[0].z + own.x;
        const float4 v = halves4(*cell);
        if (all(v == 0.0f)) return;
        if (many == kOpen) {  // more than are told apart: the first one is all laid
            s.left *= 1.0f - open[0].covers;
            for (uint i = 1u; i < kOpen; ++i) open[i - 1u] = open[i];
            --many;
        }
        const float3 far = asfloat(P[PLANE_FAR / 4]).xyz;
        const float4 disc = asfloat(P[PLANE_DISC / 4]);
        OpenPlane o;
        o.which = p, o.word = words[p], o.light = v.xyz;
        o.covers = (flags & PLANE_IS_COLOURED) != 0u ? halves4(*(cell + 256u * tiles)).xyz : float3(v.w);
        o.laid = 0.0f, o.rest = restOf<TURNS, BLURS, SMEARS>(p, count);
        o.near = linear(far, float2(pixel)), o.slope = far.xy, o.past = far.xy * clamp(linear(disc.xyz, float2(pixel)), -disc.w, disc.w);
        open[many++] = o;
    }
    // How much of what is nearer by `d` here, by `slope` more a pixel on and by `past` across the lens, is in front.
    static float front(float d, float2 slope, float2 past) {
        const float reach = sqrt(dot(past, past) + (1.0f / 3.0f) * dot(slope, slope));  // a pixel spreads as a disc of 1 / sqrt(3)
        return reach > 1e-6f * abs(d) ? discUpTo(d / reach) : d > 0.0f ? 1.0f : 0.0f;
    }
    // Lays what lies in front of layer k.
    [mutating] void upTo<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(inout Laid s, int k) {
        for (uint p = 0u; p < g.planes; ++p) {
            const uint word = words[p];
            if ((word & SEEN_SHOWS) != 0u && int(highOf(word)) > k && highOf(word) <= before) begin<TURNS, BLURS, SMEARS>(s, p, uint(k + 1));
        }
        before = uint(max(k, 0));
        if (many == 0u) return;
        float now[kOpen];
        bool any_ = false;
        for (uint i = 0u; i < many; ++i) {
            const OpenPlane o = open[i];
            now[i] = int(lowOf(o.word)) > k ? 1.0f : int(highOf(o.word)) <= k ? 0.0f : max(front(o.near - runningNear(uint(k)), o.slope, o.past), o.laid);
            any_ = any_ || now[i] > o.laid;
        }
        if (!any_) return;
        for (uint i = 0u; i < many; ++i) {
            const OpenPlane o = open[i];
            if (now[i] <= o.laid) continue;
            float3 v = float3((now[i] - o.laid) * o.rest);
            for (uint j = 0u; j < many; ++j) {
                if (j == i) continue;
                const OpenPlane c = open[j];
                float is = c.laid;
                if (now[j] > c.laid) {
                    const float d = c.near - o.near;
                    is += (now[j] - c.laid) * (abs(d) <= 1e-6f * o.near && all(c.slope == o.slope) ? (c.which > o.which ? 1.0f : 0.0f) : front(d, c.slope - o.slope, c.past - o.past));
                }
                v *= 1.0f - (is * c.rest) * c.covers;
            }
            s.light += s.mean * s.left * v * o.light;
        }
        uint kept = 0u;
        for (uint i = 0u; i < many; ++i) {
            OpenPlane o = open[i];
            o.laid = now[i];
            if (o.laid >= 1.0f && o.rest >= 1.0f) s.left *= 1.0f - o.covers;
            else open[kept++] = o;
        }
        many = kept;
    }
    // Layer k has been laid.
    [mutating] void passed<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(inout Laid s, uint k) {
        const uint own = standsOn(k);
        if (own == 0u) return;
        for (uint i = 0u; i < many; ++i) {
            if (open[i].which + 1u != own || open[i].rest >= 1.0f) continue;
            open[i].rest = restOf<TURNS, BLURS, SMEARS>(open[i].which, k);
            if (open[i].rest >= 1.0f && open[i].laid >= 1.0f) {
                s.left *= 1.0f - open[i].covers;
                open[i] = open[--many];
            }
            return;
        }
    }
};
