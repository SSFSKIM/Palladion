// engine.world2d: layers that all face the camera (world_lay.slang). What lays planes among them is another module, so that
// a scene without any has it neither to compile nor to read.
static const bool kHasPlanes = false;
#include "world_lay.slang"

// `SHARES`: a tile where a picture itself moves, which its pixels read together, and no other; without it, all others.
void layTile<let TURNS : bool, let BLURS : bool, let SMEARS : bool, let SHARES : bool>(uint3 group, uint lane) {
    const uint slot = group.y * g.columns + group.x;
    if (slot >= g.count) return;
    const uint tile = g.begin + slot, each = wordsEach();
    const uint2 corner = kTile * uint2(tile % across(), tile / across()), pixel = corner + uint2(lane & 15u, lane >> 4);
    const bool inside = pixel.x < g.width && pixel.y < g.height;
    if (!SHARES && !inside) return;
    const float2 q = float2(pixel);
    uint* found = g.seen + tile * each;
    bool several = false;
    if (SMEARS) {
        uint moving = 0u;
        bool shares = false;
        for (uint k = g.layers; k > 0u;) {
            const Group of = Group(found, k);
            if (of.there && (of.flags & WORLD_IS_SMEARED) != 0u && (of.is & SEEN_FINE) != 0u) {
                ++moving;
                shares = shares || of.shares();
            }
            if ((of.is & SEEN_HIDES) != 0u) break;
        }
        if (shares != SHARES) return;
        several = moving > 1u && g.alone == 0u;
    }
    Laid s = Laid(lane);
    if (!inside) s.left = float3(0.0f);
    for (uint k = g.layers; k > 0u;) {
        const Group of = Group(found, k);
        if (!of.there) break;
        const uint top = of.top, mask = of.mask;
        const bool open = any(s.left > 0.0f) && s.mean > 0.0f, multiplies = (of.flags & WORLD_IS_MULTIPLY) != 0u;
        if (!SMEARS || (of.flags & WORLD_IS_SMEARED) == 0u) {
            if (open) s.lay(together<TURNS, BLURS, false>(top, mask, q), multiplies);
        } else {
            uint4* L = layerOf(top);
            const float2 back = gain(L, 0u, q), on = gain(L, 1u, q);
            const bool fine = (of.is & SEEN_FINE) != 0u, apart = fine && several;  // the same in the tile
            const float grain = asfloat(L[WORLD_SHARE / 4].y), most = multiplies ? max(asfloat(L[WORLD_FLAGS / 4].w) * decode1(asfloat(L[WORLD_MOST / 4].w)), 1.0f) : 1.0f;
            if (!SHARES || !of.shares()) {
                if (open) {
                    // Alone, along its own way: a picture itself in a few reads, and the lens's copies by the card's filter.
                    const float way = length(back) + length(on), cells = cellsOn(L, way);
                    // A read of a copy takes sixteen cells along a straight line; on a very long way they lie further apart.
                    uint parts = 4u, reads = 1u;
                    if (of.pictures) parts = fine ? stepsFor(min(pathIn(L, float2(corner) + 7.5f, grain), 8.0f)) : 4u;
                    else if (apart) parts = max(stepsFor(way / grain), 4u), reads = clamp(uint(ceil(cells / float(16u * parts))), 1u, 4u);
                    else if (fine) parts = clamp(uint(ceil(max(0.25f * cells, sqrt(2.0f * length(back + on) / grain)))), 1u, 32u);
                    const float step = 1.0f / float(parts * reads);
                    float4 mean = float4(0.0f);
                    float3 factors = float3(0.0f);
                    if (apart) s.open();
                    float2 from = q + back;
                    for (uint i = 0u; i < parts; ++i) {
                        float4 v = float4(0.0f);
                        if (of.pictures) v = together<TURNS, BLURS, true>(top, mask, along(q, back, on, (float(i) + 0.5f) / float(parts)));
                        else
                            for (uint r = 0u; r < reads; ++r) {
                                const float2 to = along(q, back, on, float(i * reads + r + 1u) * step);
                                v += (1.0f / float(reads)) * togetherAlong(top, mask, 0.5f * (from + to), to - from);
                                from = to;
                            }
                        if (apart) s.layPart(v, multiplies, i * kParts / parts, kParts / parts, most, factors);
                        else mean += v * (1.0f / float(parts));
                    }
                    if (apart) s.close(multiplies, most, factors);
                    else s.lay(mean, multiplies);
                }
            } else {
                Layers<TURNS, BLURS> layers;
                layers.top = top, layers.mask = mask;
                const uint pieces = piecesOf(layers, float2(corner), grain), parts = max(stepsFor(pathIn(L, float2(corner) + 7.5f, grain)), 2u * pieces), each = parts / pieces;
                if (lane < pieces) sPath[lane] = pathOf(layers, float2(corner), grain, lane, pieces);
                float4 mean = float4(0.0f);
                float3 factors = float3(0.0f);
                bool opened = false;
                for (uint n = 0u; n < pieces; ++n) {
                    GroupMemoryBarrierWithGroupSync();  // the layer before may still be read from
                    const Path p = sPath[n];
                    readHere(layers, p, lane);
                    if (!open) continue;
                    const Piece at = Piece(back, on, n, pieces);
                    const float2 o = q + at.middle - p.centre;
                    const Half h[2] = { halfOf(p, o, at.back, float2(0.0f)), halfOf(p, o, float2(0.0f), at.on) };
                    if (!apart || pieces == 1u) {
                        const float4 all_ = 0.5f * (meanOf(p, h[0], 0.0f, 1.0f) + meanOf(p, h[1], 0.0f, 1.0f));
                        // Alone, or not there, or all there with nothing before it: the parts would tell nothing more.
                        if (!apart || all(all_ < 1.0f / 16384.0f) || (s.even && all_.w >= 1.0f - 1.0f / 1024.0f)) {
                            mean += all_ * (1.0f / float(pieces));
                            continue;
                        }
                    }
                    if (!opened) s.open(), opened = true;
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
                if (opened) s.close(multiplies, most, factors);
                else if (open) s.lay(mean, multiplies);
            }
        }
        if ((of.is & SEEN_HIDES) != 0u) {
            s.left = float3(0.0f);
            break;
        }
    }
    if (inside) g.picture[pixel] = roundHalf4(float4(s.light + s.mean * s.left * g.background.xyz, 1.0f));
}

#define LAY(NAME, TURNS, BLURS, SMEARS, SHARES) \
    [shader("compute")] [numthreads(256, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { layTile<TURNS, BLURS, SMEARS, SHARES>(group, lane); }

LAY(lay, false, false, false, false)
LAY(layTurned, true, false, false, false)
LAY(layBlurred, false, true, false, false)
LAY(layBlurredTurned, true, true, false, false)
LAY(laySmeared, false, false, true, false)
LAY(laySmearedTurned, true, false, true, false)
LAY(laySmearedBlurred, false, true, true, false)
LAY(laySmearedBlurredTurned, true, true, true, false)
LAY(layShared, false, false, true, true)
LAY(laySharedTurned, true, false, true, true)
LAY(laySharedBlurred, false, true, true, true)
LAY(laySharedBlurredTurned, true, true, true, true)
