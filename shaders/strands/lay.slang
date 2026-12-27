// What the strands of a frame cover of each pixel in each quarter of the shutter and send to it (engine.strands.drawn, cpp's tiles.cpp): a tile's pieces one
// after another, the nearest first (tiles.slang), until nothing more comes through.
//
// A piece covers the exact share of a pixel's square that a strip as wide as it does; over a quarter of the shutter it is as if the square were as wide again by
// the way that the piece goes in it. Of what stands before a piece the pixel says how near its plane is at eight moments and how that leans (engine.solids), and what
// comes through what is transparent there at four.
import palladion.gpu.push;
#include "tiles.h.slang"
#include "../regions/solids.h.slang"
#include "../tier1/half16.slang"
struct Push {
    StrandPoint* points;
    StrandPair* pairs;
    uint2* ranges;
    SolidAsked* asked;  // regions/solids.h.slang's, of all who ask
    uint width, height;
    SolidPixel* solid;
    VeilPixel* veil;
    DescriptorHandle<RWTexture2D<float4>> part0, part1, part2, part3, more;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

// The integral up to x of what a pixel shows of a line's cross-section: two boxes laid over one another, a the wider. From 0 to 1.
float upTo(float x, float a, float b) {
    const float out_ = 0.5 * (a + b), in_ = 0.5 * (a - b), c = abs(x), d = max(out_ - c, 0.0);
    const float r = c <= in_ ? c / a : 0.5 - 0.5 * d * d / (a * b);
    return x < 0.0 ? 0.5 - r : 0.5 + r;
}
// The pixel's square and the way gone in a quarter, seen along a way: three boxes, of which the two smaller go as one.
float2 boxes(float2 way, float gone) {
    const float2 w = abs(way), square = float2(max(w.x, w.y), min(w.x, w.y));
    const float big = max(square.x, gone), small = min(square.x, gone);
    return max(float2(big, sqrt(square.y * square.y + small * small)), 1e-3);
}
// The means over a strand's width of the place there and of (3 place place - 1) / 2 of its light: points.slang's.
float2 sidesOf(uint y) { return float2(int2(int(y << 8), int(y)) >> 24) * (1.0 / 127.0); }
groupshared uint gsOpen;

[shader("compute")]
[numthreads(kStrandTile, kStrandTile, 1)]
void csLay(uint3 group : SV_GroupID, uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    const uint2 size = uint2(g.width, g.height), pixel = id.xy;
    const uint2 range = g.ranges[group.y * strandTiles(size).x + group.x];
    const SolidAsked standing = g.asked[pixel.y / kSolidTile * ((g.width + kSolidTile - 1u) / kSolidTile) + pixel.x / kSolidTile];
    const uint ask = standing.word;
    const bool inside = all(pixel < size);
    const uint own = hasSolids(ask) ? solidPlace(ask, pixel) : 0u;
    // Of each quarter the two halves: how near the solid thing's plane is in the pixel's middle, and how it leans.
    float4 solidA = 0.0, solidB = 0.0;
    float4x2 leanA = float4x2(0.0), leanB = float4x2(0.0);
    if (inside && hasSolids(ask) && (ask & ASKS_SOLID) != 0u) {
        const SolidPixel its = { loadAligned<16>((uint4*)(g.solid + own)), loadAligned<16>((uint4*)(g.solid + own) + 1) };
        const SolidMoments it = momentsOf(its, standing);
        solidA = float4(it.near[0].xz, it.near[1].xz), solidB = float4(it.near[0].yw, it.near[1].yw);
        [ForceUnroll] for (uint q = 0; q < 4u; ++q) {
            const uint i = q % 2u * 2u;
            leanA[q] = float2(it.right[q / 2u][i], it.down[q / 2u][i]), leanB[q] = float2(it.right[q / 2u][i + 1u], it.down[q / 2u][i + 1u]);
        }
    }
    float4 veil = 0.0, lets = 1.0;
    if (inside && hasSolids(ask) && (ask & ASKS_VEIL) != 0u) {
        const uint4 of = g.veil[own].of;
        [ForceUnroll] for (uint q = 0; q < 4u; ++q) {
            const float2 it = unpackHalf2(of[q]);
            veil[q] = it.x, lets[q] = it.y;
        }
    }
    const float2 x = float2(pixel) + 0.5;
    float4 openA = 1.0, openB = 1.0, behind = 0.0, away = 0.0;
    float3 light[4] = { float3(0.0), float3(0.0), float3(0.0), float3(0.0) };
    float most = inside ? 1.0 : 0.0;
    [loop] for (uint i = range.x; i < range.y; ++i) {
        if (((i - range.x) & 15u) == 15u) {
            GroupMemoryBarrierWithGroupSync();
            if (lane == 0u) gsOpen = 0u;
            GroupMemoryBarrierWithGroupSync();
            if (most > 0.003) InterlockedOr(gsOpen, 1u);
            GroupMemoryBarrierWithGroupSync();
            if (gsOpen == 0u) break;
        }
        if (most <= 0.0) continue;
        const uint piece = g.pairs[i].piece;
        const StrandPoint a = g.points[piece], b = g.points[piece + 1u];
        const float2 wa = unpackHalf2(a.wide), wb = unpackHalf2(b.wide), ga = unpackHalf2(a.goes), gb = unpackHalf2(b.goes);
        const float4 q = float4(-0.375, -0.125, 0.125, 0.375);  // the quarters' middles, from the shutter's
        most = 0.0;
        [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
            // On the parabola through its three places, with the way it goes there in a quarter.
            const float s = q[k], s2 = 2.0 * s * s;
            const float2 pa = a.middle + (a.shuts - a.opens) * s + (a.opens + a.shuts - 2.0 * a.middle) * s2, pb = b.middle + (b.shuts - b.opens) * s + (b.opens + b.shuts - 2.0 * b.middle) * s2;
            const float2 u = pb - pa, to = x - pa;
            const float len = max(length(u), 1e-4);
            const float2 way = u / len, n = float2(-way.y, way.x);
            const float d = dot(to, n), l = dot(to, way), f = saturate(l / len), wide = lerp(wa.x, wb.x, f);
            const float2 goes = 0.25 * (lerp(a.shuts - a.opens, b.shuts - b.opens, f) + 4.0 * s * lerp(a.opens + a.shuts - 2.0 * a.middle, b.opens + b.shuts - 2.0 * b.middle, f));
            const float2 across = boxes(n, abs(dot(goes, n))), along = boxes(way, abs(dot(goes, way)));
            if (abs(d) < 0.5 * (wide + across.x + across.y)) {
                const float cover = min((upTo(d + 0.5 * wide, across.x, across.y) - upTo(d - 0.5 * wide, across.x, across.y)) * (upTo(l, along.x, along.y) - upTo(l - len, along.x, along.y)) * lerp(wa.y, wb.y, f), 1.0);
                if (cover > 0.0) {
                    // How near it is there: that goes evenly on the picture.
                    const float na = a.near * (1.0 + (s < 0.0 ? ga.x : ga.y) * abs(2.0 * s)), nb = b.near * (1.0 + (s < 0.0 ? gb.x : gb.y) * abs(2.0 * s)), near = lerp(na, nb, f);
                    const float2 aside = n * -clamp(d, -0.5 * wide - 0.5, 0.5 * wide + 0.5);
                    const float beforeA = solidBeside(solidA[k], leanA[k], aside), beforeB = solidBeside(solidB[k], leanB[k], aside);
                    const float hasA = near >= beforeA ? openA[k] * cover : 0.0, hasB = near >= beforeB ? openB[k] * cover : 0.0, has = 0.5 * (hasA + hasB);
                    const bool under = near < veil[k];
                    const float3 its = lerp(float3(unpackHalf2(a.light.x), unpackHalf2(a.light.y).x), float3(unpackHalf2(b.light.x), unpackHalf2(b.light.y).x), f);
                    // What of its width the pixel shows, from -1 to 1: more light comes from where its lamps' glints are.
                    float uneven = 1.0;
                    if (wide > 0.4) {
                        const float2 e = lerp(sidesOf(a.light.y), sidesOf(b.light.y), f), at = clamp((d + float2(-0.5, 0.5) * across.x) / (0.5 * wide), -1.0, 1.0);
                        uneven = max(1.0 + 1.5 * e.x * (at.x + at.y) + 2.5 * e.y * (at.x * at.x + at.x * at.y + at.y * at.y - 1.0), 0.0);
                    }
                    light[k] += its * (has * uneven * (under ? lets[k] : 1.0));
                    openA[k] -= hasA, openB[k] -= hasB, away[k] += has / near, behind[k] += under ? has : 0.0;
                }
            }
            most = max(most, max(openA[k], openB[k]));
        }
    }
    if (!inside) return;
    const float4 has = 1.0 - 0.5 * (openA + openB);
    g.part0[pixel] = float4(min(light[0], 65024.0), has.x), g.part1[pixel] = float4(min(light[1], 65024.0), has.y);
    g.part2[pixel] = float4(min(light[2], 65024.0), has.z), g.part3[pixel] = float4(min(light[3], 65024.0), has.w);
    const float all = dot(has, float4(0.25));
    g.more[pixel] = float4(all, 0.25 * dot(behind, float4(1.0)), 0.25 * min(dot(away, float4(1.0)), 65024.0), all);
}
