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

// Lays a moving layer by its reads along pixel q's own way, `parts` of the shutter and so many reads in each: a picture itself
// a read a part, and the lens's copies by the card's filter; or adds them to its mean.
void layAlong<let TURNS : bool, let BLURS : bool>(inout Laid s, inout float4 mean, inout float3 factors, Group of, bool apart, uint parts, uint reads, float2 q, float2 back, float2 on, float most) {
    const float step = 1.0f / float(parts * reads);
    float2 from = q + back;
    for (uint i = 0u; i < parts; ++i) {
        float4 v = float4(0.0f);
        if (of.pictures) v = together<TURNS, BLURS, true>(of.top, of.mask, along(q, back, on, (float(i) + 0.5f) / float(parts)));
        else
            for (uint r = 0u; r < reads; ++r) {
                const float2 to = along(q, back, on, float(i * reads + r + 1u) * step);
                v += (1.0f / float(reads)) * togetherAlong(of.top, of.mask, 0.5f * (from + to), to - from);
                from = to;
            }
        if (apart) s.layPart(v, (of.flags & WORLD_IS_MULTIPLY) != 0u, i * kParts / parts, kParts / parts, most, factors);
        else mean += v * (1.0f / float(parts));
    }
}

// As world2d.slang's, which has two kernels for what is one here: what lays the planes would be compiled into both.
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
    if (SMEARS) {
        uint moving = 0u;
        for (uint k = g.layers; k > 0u;) {
            const Group of = Group(found, k);
            if (of.there && (of.flags & WORLD_IS_SMEARED) != 0u && (of.is & SEEN_FINE) != 0u) ++moving;
            if ((of.is & SEEN_HIDES) != 0u) break;
        }
        several = moving > 1u && g.alone == 0u;
    }
    Laid s = Laid(lane);
    if (!inside) s.left = float3(0.0f);
    Planes planes = Planes(planeWords(tile), found, pixel);
    const uint stop = planes.hides();
    // The planes that are left behind the last layer. A compiler writes all of what lays a plane into each place that asks for it, so
    // where the shutter is open, which makes that long, they are a turn of their own of this loop; else after it, which is faster.
    for (uint k = g.layers; SMEARS || k > 0u;) {
        const Group of = Group(found, k);
        const bool last = !of.there || of.top < stop;
        if (last && !SMEARS) break;
        const uint top = last ? 0u : of.top, mask = last ? 0u : of.mask, flags = last ? 0u : of.flags;
        planes.ready<TURNS, BLURS, SMEARS>(s, last ? -1 : int(top), corner, lane);
        const bool open = any(s.left > 0.0f) && s.mean > 0.0f, multiplies = (flags & WORLD_IS_MULTIPLY) != 0u;
        uint4* L = layerOf(top);
        const bool fine = (of.is & SEEN_FINE) != 0u, moves = SMEARS && !last && (flags & WORLD_IS_SMEARED) != 0u, shares = moves && of.shares();  // the same in the tile
        const float most = multiplies ? max(asfloat(L[WORLD_FLAGS / 4].w) * decode1(asfloat(L[WORLD_MOST / 4].w)), 1.0f) : 1.0f;
        float4 mean = float4(0.0f);         // the layer's over the shutter,
        bool apart = moves && fine && several;  // or it is laid part by part
        float3 factors = float3(0.0f);
        uint parts = 4u, reads = 1u, pieces = 1u;
        float2 back = float2(0.0f), on = float2(0.0f);
        Layers<TURNS, BLURS> layers;
        layers.top = top, layers.mask = mask;
        if (moves) {
            back = gain(L, 0u, q), on = gain(L, 1u, q);
            const float grain = asfloat(L[WORLD_SHARE / 4].y), path = pathIn(L, float2(corner) + 7.5f, grain);
            if (shares) {
                pieces = piecesOf(layers, float2(corner), grain), parts = max(stepsFor(path), 2u * pieces);
                if (lane < pieces) sPath[lane] = pathOf(layers, float2(corner), grain, lane, pieces);
            } else if (of.pictures) {
                parts = fine ? stepsFor(min(path, 8.0f)) : 4u;
            } else if (fine) {
                // A read of a copy takes sixteen cells along a straight line; on a very long way they lie further apart.
                const float way = length(back) + length(on), cells = cellsOn(L, way);
                if (apart) parts = max(stepsFor(way / grain), 4u), reads = clamp(uint(ceil(cells / float(16u * parts))), 1u, 4u);
                else parts = clamp(uint(ceil(max(0.25f * cells, sqrt(2.0f * length(back + on) / grain)))), 1u, 32u);
            }
        }
        // By the pieces of the shutter that the tile's reads are cut into; whatever else shows is one.
        for (uint n = 0u; n < pieces; ++n) {
            Path p = {};
            Half h[2] = { {}, {} };
            float4 all_ = float4(0.0f);  // the piece's mean
            if (!last && (flags & WORLD_IS_LEANING) != 0u) {
                const uint4 head = L[WORLD_FLAGS / 4];
                float4 v[2];
                meanOfPlane<SMEARS>(head.y, pixel, corner, lane, v);
                all_ = float4(asfloat(head.w) * v[0].xyz, (flags & WORLD_IS_PLUS) != 0u ? 0.0f : asfloat(head.z) * v[0].w);
            } else if (shares) {
                GroupMemoryBarrierWithGroupSync();  // the layer before may still be read from
                p = sPath[n];
                readHere(layers, p, lane);
                if (!open) continue;
                const Piece at = Piece(back, on, n, pieces);
                const float2 o = q + at.middle - p.centre;
                h[0] = halfOf(p, o, at.back, float2(0.0f)), h[1] = halfOf(p, o, float2(0.0f), at.on);
                if (!apart || pieces == 1u) all_ = 0.5f * (meanOf(p, h[0], 0.0f, 1.0f) + meanOf(p, h[1], 0.0f, 1.0f));
                // Not there, or all there with nothing before it, the parts would tell nothing more.
                if (pieces == 1u && (all(all_ < 1.0f / 16384.0f) || (s.even && all_.w >= 1.0f - 1.0f / 1024.0f))) apart = false;
            } else if (!last && open) {
                if (!moves || apart) all_ = together<TURNS, BLURS, false>(top, mask, q);
                else layAlong<TURNS, BLURS>(s, all_, factors, of, false, parts, reads, q, back, on, most);
            }
            if (n == 0u) {
                float4 covers = all_;  // about, where a plane meets it
                if (pieces > 1u) covers = layers.at(q);
                // The planes before this layer, which only one that shows here asks for: they meet one another whole else. The cover of
                // one that adds or multiplies doesn't tell where it is.
                if (last || any(covers > 0.0f)) s.veil = planes.upTo<TURNS, BLURS, true>(s, last ? -1 : int(top), mask, (flags & (WORLD_IS_PLUS | WORLD_IS_MULTIPLY)) != 0u ? 0.0f : covers.w);
            }
            if (!open) continue;
            if (moves && !shares && apart) {
                s.open();
                layAlong<TURNS, BLURS>(s, mean, factors, of, apart, parts, reads, q, back, on, most);
            } else if (!apart) {
                mean += (1.0f / float(pieces)) * all_;
            } else {
                if (n == 0u) s.open();
                const uint each = parts / pieces;
                float4 before = float4(0.0f);  // the sum up to where the part begins
                for (uint i = 0u; i < each; ++i) {
                    const uint half_ = 2u * i / each, in = i - half_ * (each / 2u);
                    const float step = 2.0f / float(each), a = float(in) * step;
                    float4 v;
                    if (abs(h[half_].to - h[half_].from) * step < 1.0f) v = meanOf(p, h[half_], a, a + step);
                    else {
                        const float from = h[half_].from, across = h[half_].to - from;
                        if (in == 0u) before = upTo(p, h[half_], from);
                        const float4 after = upTo(p, h[half_], from + across * (a + step));
                        v = max((after - before) * (1.0f / (across * step)), float4(0.0f));
                        before = after;
                    }
                    s.layPart(v, multiplies, (n * each + i) * kParts / parts, kParts / parts, most, factors);
                }
            }
        }
        if (last) break;
        if (open && !apart) s.lay(mean, multiplies);
        if (open && apart) s.close(multiplies, most, factors);
        planes.passed<TURNS, BLURS, SMEARS>(s, k);
        if ((of.is & SEEN_HIDES) != 0u) {
            s.left = float3(0.0f);
            break;
        }
    }
    if (!SMEARS) planes.ready<TURNS, BLURS, SMEARS>(s, -1, corner, lane), planes.upTo<TURNS, BLURS, false>(s, -1, 0u, 0.0f);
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
