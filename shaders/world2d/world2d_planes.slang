// engine.world2d.planes: layers in the world and planes among them (world_lay.slang, world_planes.slang).
static const bool kHasPlanes = true;
#include "world_lay.slang"

[shader("compute")]
[numthreads(64, 1, 1)]
void findPlanes(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint at = 64u * (group.y * g.columns + group.x) + lane;
    if (at >= g.count * g.planes) return;
    const uint tile = g.begin + at / g.planes, p = at % g.planes;
    planeWords(tile)[p] = foundPlane(p, uint2(tile % across(), tile / across()));
}

// As world2d.slang's, but that what moves is read in one straight piece of the shutter, and the lens's copies with the rest. What
// lays the planes would be compiled into both kernels, so here is one.
void layTile<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(uint3 group, uint lane) {
    const uint slot = group.y * g.columns + group.x;
    if (slot >= g.count) return;
    const uint tile = g.begin + slot, each = wordsEach();
    const uint2 corner = kTile * uint2(tile % across(), tile / across()), pixel = corner + uint2(lane & 15u, lane >> 4);
    const bool inside = pixel.x < g.width && pixel.y < g.height;
    if (!SMEARS && !inside) return;
    const float2 q = float2(pixel);
    uint* found = g.seen + tile * each;
    bool several = false;
    if (SMEARS && g.alone == 0u) {
        uint moving = 0u;
        bool counted = false;  // the neighbours that this layer moves with
        for (uint k = 0u; k < g.layers; ++k) {
            const uint is = found[k / 8u] >> (4u * (k % 8u)), flags = flagsOf(k);
            if ((flags & WORLD_IS_WITH) == 0u) counted = false;
            if ((is & SEEN_HIDES) != 0u) moving = 0u, counted = false;
            if ((is & SEEN_FINE) == 0u || (flags & WORLD_IS_SMEARED) == 0u || counted) continue;
            ++moving, counted = true;
        }
        several = moving > 1u;
    }
    Laid s = Laid(lane);
    if (!inside) s.left = float3(0.0f);
    Planes planes = Planes(planeWords(tile), found, pixel);
    const uint stop = planes.hides();
    // The planes that are left behind the last layer. A compiler writes all of what lays a plane into each place that asks for it, so
    // where the shutter is open, which makes that long, they are a turn of their own of this loop; else after it, which is faster.
    const bool turn = SMEARS;
    const uint also = turn ? 1u : 0u;
    for (uint n = g.layers + also; n-- > 0u;) {
        const bool last = turn && n <= stop;
        if (!turn && n < stop) break;
        const uint top = last ? 0u : n - also, flags = last ? 0u : flagsOf(top);
        uint k = top, is = 0u, mask = 0u;
        if (!last) {
            const uint word = found[k / 8u];
            if (word == 0u) {  // nothing of these eight
                n = k / 8u * 8u + also;
                continue;
            }
            is = word >> (4u * (k % 8u)), mask = (is & SEEN_SHOWS) != 0u ? 1u : 0u;
            while ((flagsOf(k) & WORLD_IS_WITH) != 0u && (is & SEEN_HIDES) == 0u) {
                --k;
                const uint next = found[k / 8u] >> (4u * (k % 8u));
                if ((next & SEEN_SHOWS) != 0u) mask |= 1u << (top - k), is |= next;
            }
            n = k + also;
            if (mask == 0u) continue;
        }
        planes.ready<TURNS, BLURS, SMEARS>(s, turn && last ? -1 : int(top), corner, lane);
        const bool open = any(s.left > 0.0f) && s.mean > 0.0f, multiplies = (flags & WORLD_IS_MULTIPLY) != 0u;
        uint4* L = layerOf(top);
        float4 mean = float4(0.0f);  // the layer's over the shutter,
        bool apart = false;          // or it is laid part by part
        uint reads = 0u;
        float2 back = float2(0.0f), on = float2(0.0f);
        Path p = {};
        Half h[2] = {{}, {}};
        if (turn && last) {
        } else if ((flags & WORLD_IS_LEANING) != 0u) {
            const uint4 head = L[WORLD_FLAGS / 4];
            float4 v[2];
            meanOfPlane<SMEARS>(head.y, pixel, corner, lane, v);
            mean = float4(asfloat(head.w) * v[0].xyz, (flags & WORLD_IS_PLUS) != 0u ? 0.0f : asfloat(head.z) * v[0].w);
        } else if (!SMEARS || (flags & WORLD_IS_SMEARED) == 0u) {
            if (open) mean = together<TURNS, BLURS, false>(top, mask, q);
        } else {
            back = gain(L, 0u, q), on = gain(L, 1u, q);
            const bool fine = (is & SEEN_FINE) != 0u;
            Layers<TURNS, BLURS> moves;
            moves.top = top, moves.mask = mask;
            GroupMemoryBarrierWithGroupSync();  // the one before may still be read
            if (lane == 0u) sPath[0] = pathOf(moves, float2(corner), asfloat(L[WORLD_SHARE / 4].y));
            GroupMemoryBarrierWithGroupSync();
            p = sPath[0];
            p.shared = fine && p.shared, reads = fine ? p.steps : 4u;  // the same in the tile
            if (p.shared) readShared(moves, p, lane);
            if (open) {
                if (p.shared) {
                    h[0] = halfOf(p, q - p.centre, back, float2(0.0f)), h[1] = halfOf(p, q - p.centre, float2(0.0f), on);
                    mean = 0.5f * (meanOf(p, h[0], 0.0f, 1.0f) + meanOf(p, h[1], 0.0f, 1.0f));
                }
                // Alone, or not there, or all there with nothing before it, the parts would tell nothing more.
                apart = fine && several && !(p.shared && (all(mean < 1.0f / 16384.0f) || (s.even && mean.w >= 1.0f - 1.0f / 1024.0f)));
                if (!apart && !p.shared)
                    for (uint i = 0u; i < reads; ++i) mean += together<TURNS, BLURS, true>(top, mask, along(q, back, on, (float(i) + 0.5f) / float(reads))) * (1.0f / float(reads));
                if (apart && !p.shared) mean = together<TURNS, BLURS, false>(top, mask, q);  // what it covers, about, where a plane meets it
            }
        }
        // The planes before this layer, which only one that shows here asks for: they meet one another whole else. The cover of
        // one that adds or multiplies doesn't tell where it is.
        if ((turn && last) || apart || any(mean > 0.0f)) s.veil = planes.upTo<TURNS, BLURS, true>(s, turn && last ? -1 : int(top), mask, (flags & (WORLD_IS_PLUS | WORLD_IS_MULTIPLY)) != 0u ? 0.0f : mean.w);
        if (turn && last) break;
        if (open && !apart) s.lay(mean, multiplies);
        if (open && apart) {
            s.open();
            const float most = multiplies ? max(asfloat(L[WORLD_FLAGS / 4].w) * decode1(asfloat(L[WORLD_MOST / 4].w)), 1.0f) : 1.0f;
            float3 factors = float3(0.0f);
            float4 before = float4(0.0f);  // the sum up to where the part begins
            for (uint i = 0u; i < reads; ++i) {
                const uint half_ = 2u * i / reads, in = i - half_ * (reads / 2u);
                const float step = 2.0f / float(reads), a = float(in) * step;
                float4 v;
                if (!p.shared) v = together<TURNS, BLURS, true>(top, mask, along(q, back, on, (float(i) + 0.5f) / float(reads)));
                else if (abs(h[half_].to - h[half_].from) * step < 1.0f) v = meanOf(p, h[half_], a, a + step);
                else {
                    const float from = h[half_].from, across = h[half_].to - from;
                    if (in == 0u) before = upTo(p, h[half_], from);
                    const float4 after = upTo(p, h[half_], from + across * (a + step));
                    v = max((after - before) * (1.0f / (across * step)), float4(0.0f));
                    before = after;
                }
                s.layPart(v, multiplies, i * kParts / reads, kParts / reads, most, factors);
            }
            s.close(multiplies, most, factors);
        }
        planes.passed<TURNS, BLURS, SMEARS>(s, k);
        if ((is & SEEN_HIDES) != 0u) {
            s.left = float3(0.0f);
            break;
        }
    }
    if (!turn) planes.ready<TURNS, BLURS, SMEARS>(s, -1, corner, lane), planes.upTo<TURNS, BLURS, false>(s, -1, 0u, 0.0f);
    if (inside) g.picture[pixel] = roundHalf4(float4(s.light + s.mean * s.left * g.background.xyz, 1.0f));
}

#define LAY(NAME, TURNS, BLURS, SMEARS)         \
    [shader("compute")] [numthreads(256, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { layTile<TURNS, BLURS, SMEARS>(group, lane); }

LAY(layPlanes, false, false, false)
LAY(layTurnedPlanes, true, false, false)
LAY(layBlurredPlanes, false, true, false)
LAY(layBlurredTurnedPlanes, true, true, false)
LAY(laySmearedPlanes, false, false, true)
LAY(laySmearedTurnedPlanes, true, false, true)
LAY(laySmearedBlurredPlanes, false, true, true)
LAY(laySmearedBlurredTurnedPlanes, true, true, true)
