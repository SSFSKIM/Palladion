// What the strands of a frame cover of each pixel in each quarter of the shutter and send to it (engine.strands.drawn, cpp's tiles.cpp): a tile's pieces one
// after another, the nearest first (tiles.slang), until nothing more comes through.
//
// A piece covers the exact share of a pixel's square that a strip as wide as it does; over a quarter of the shutter it is as if the square were as wide again by
// the way that the piece goes in it. Of what stands before a piece the pixel says how near its plane is at eight moments and how that leans (engine.solids), and what
// comes through what is transparent there at four.
//
// The tile's 64 threads take 64 pieces at a time: each sets one of them up and says which of the pixels it touches; then each does one of the pixels, of which most
// are touched by few of the 64. csLay does the tiles that something comes into, csNone the others.
import palladion.gpu.push;
#include "tiles.h.slang"
#include "../regions/solids.h.slang"
#include "../tier1/half16.slang"
struct Push {
    StrandPoint* points;
    StrandPair* pairs;
    uint2* ranges;      // of each tile, then which have any
    SolidAsked* asked;  // regions/solids.h.slang's, of all who ask
    uint width, height;
    SolidPixel* solid;
    VeilPixel* veil;
    DescriptorHandle<RWTexture2D<float4>> part0, part1, part2, part3, more;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

static const uint kPixels = kStrandTile * kStrandTile, kAtOnce = 64u;
static const float kStill = 0.25;  // px: what goes less than that while the shutter is open is laid as it stands in the middle
static const float kClosed = 0.003;  // of a pixel: what lies behind so little is nobody's to see

// The integral up to x of what a pixel shows of a line's cross-section: two boxes laid over one another, a the wider. From 0 to 1.
float upTo(float x, float a, float b) {
    const float out_ = 0.5 * (a + b), in_ = 0.5 * (a - b), c = abs(x), d = max(out_ - c, 0.0);
    const float r = c <= in_ ? c / a : 0.5 - 0.5 * d * d / (a * b);
    return x < 0.0 ? 0.5 - r : 0.5 + r;
}
float4 upTo4(float4 x, float4 a, float4 b) {
    const float4 out_ = 0.5 * (a + b), in_ = 0.5 * (a - b), c = abs(x), d = max(out_ - c, 0.0);
    const float4 r = select(c <= in_, c / a, 0.5 - 0.5 * d * d / (a * b));
    return select(x < 0.0, 0.5 - r, 0.5 + r);
}
// The pixel's square and the way gone in a quarter, seen along a way: three boxes, of which the two smaller go as one.
float2 boxes(float2 way, float gone) {
    const float2 w = abs(way), square = float2(max(w.x, w.y), min(w.x, w.y));
    const float big = max(square.x, gone), small = min(square.x, gone);
    return max(float2(big, sqrt(square.y * square.y + small * small)), 1e-3);
}
// The means over a strand's width of the place there and of (3 place place - 1) / 2 of its light: points.slang's.
float2 sidesOf(uint y) { return float2(int2(int(y << 8), int(y)) >> 24) * (1.0 / 127.0); }

// A piece as a tile has it, in each quarter of the shutter: where it begins, from the tile's middle, and its way; how long it is; the boxes that a pixel is across
// it and along it; and how near its ends are.
struct Laid {
    float4 atX, atY, wayX, wayY, len;
    float4 acrossA, acrossB, alongA, alongB;
    float4 nearA, nearB;
    float4 wide;          // at both ends px, and the share of that which it covers
    float3 lightA; uint sidesA;
    float3 lightB; uint sidesB;
};
groupshared Laid gsLaid[kAtOnce];
groupshared uint gsTouch[kPixels][2];  // by which of them a pixel is touched
groupshared uint gsOpen[2], gsMoves[2], gsShut[2];  // gsShut: a bit for each pixel that is closed

// Sets the piece up as the i-th; `middle`: the tile's.
void setUp(uint piece, uint i, float2 middle, uint turn) {
    const StrandPoint a = g.points[piece], b = g.points[piece + 1u];
    const float2 wa = unpackHalf2(a.wide), wb = unpackHalf2(b.wide), ga = unpackHalf2(a.goes), gb = unpackHalf2(b.goes);
    const float2 goA = a.shuts - a.opens, goB = b.shuts - b.opens, bendA = a.opens + a.shuts - 2.0 * a.middle, bendB = b.opens + b.shuts - 2.0 * b.middle;
    const bool moves = any(max(max(abs(goA), abs(goB)), 2.0 * max(abs(bendA), abs(bendB))) > kStill);
    Laid o;
    o.wide = float4(wa.x, wb.x, wa.y, wb.y);
    o.lightA = float3(unpackHalf2(a.light.x), unpackHalf2(a.light.y).x), o.lightB = float3(unpackHalf2(b.light.x), unpackHalf2(b.light.y).x);
    o.sidesA = a.light.y, o.sidesB = b.light.y;
    const float2 lead = b.middle - a.middle;
    const float along = saturate(dot(middle - a.middle, lead) / max(dot(lead, lead), 1e-8));  // where it is nearest to the tile's middle
    // The strip about it that has it in while the shutter is open, along its way in the middle.
    const float size = length(lead);
    const float2 way0 = size > 1e-6 ? lead / size : float2(1, 0), n0 = float2(-way0.y, way0.x);
    float2 low = 1e30, high = -1e30;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        // On the parabola through its three places, with the way it goes there in a quarter.
        const float s = moves ? float(k) * 0.25 - 0.375 : 0.0, s2 = 2.0 * s * s;
        const float2 pa = a.middle + goA * s + bendA * s2 - middle, pb = b.middle + goB * s + bendB * s2 - middle, u = pb - pa;
        const float len = max(length(u), 1e-4);
        const float2 way = u / len, goes = moves ? 0.25 * lerp(goA + 4.0 * s * bendA, goB + 4.0 * s * bendB, along) : 0.0;
        const float2 across = boxes(float2(-way.y, way.x), abs(dot(goes, float2(-way.y, way.x)))), on = boxes(way, abs(dot(goes, way)));
        o.atX[k] = pa.x, o.atY[k] = pa.y, o.wayX[k] = way.x, o.wayY[k] = way.y, o.len[k] = len;
        o.acrossA[k] = across.x, o.acrossB[k] = across.y, o.alongA[k] = on.x, o.alongB[k] = on.y;
        // How near it is there: that goes evenly on the picture.
        o.nearA[k] = a.near * (1.0 + (s < 0.0 ? ga.x : ga.y) * abs(2.0 * s)), o.nearB[k] = b.near * (1.0 + (s < 0.0 ? gb.x : gb.y) * abs(2.0 * s));
        const float2 r = 0.5 * max(wa.x, wb.x) + 0.5 * float2(across.x + across.y, on.x + on.y);  // the wide one's ends are cut across
        low = min(low, min(float2(dot(pa, n0), dot(pa, way0)), float2(dot(pb, n0), dot(pb, way0))) - r), high = max(high, max(float2(dot(pa, n0), dot(pa, way0)), float2(dot(pb, n0), dot(pb, way0))) + r);
    }
    gsLaid[i] = o;
    if (moves) InterlockedOr(gsMoves[turn], 1u);
    // Row by row, the pixels whose middles lie in it.
    const float half_ = 0.5 * float(kStrandTile);
    [loop] for (uint y = 0; y < kStrandTile; ++y) {
        const float at = float(y) + 0.5 - half_;
        const float2 lineOf = float2(n0.y, way0.y) * at, per = float2(n0.x, way0.x), by = select(abs(per) < 1e-5, 1e-5, per);
        const float2 p = (low - lineOf) / by, q = (high - lineOf) / by, from = min(p, q), to = max(p, q);
        const int2 x = int2(clamp(float2(ceil(max(from.x, from.y) + half_ - 0.5), floor(min(to.x, to.y) + half_ - 0.5)), -1.0, float(kStrandTile)));
        [loop] for (int j = max(x.x, 0); j <= min(x.y, int(kStrandTile) - 1); ++j) {
            const uint p = y * kStrandTile + uint(j);
            if ((gsShut[p >> 5] >> (p & 31u) & 1u) == 0u) InterlockedOr(gsTouch[p][i >> 5], 1u << (i & 31u));
        }
    }
}

[shader("compute")]
[numthreads(kStrandTile, kStrandTile, 1)]
void csNone(uint3 group : SV_GroupID, uint3 id : SV_DispatchThreadID) {
    const uint2 size = uint2(g.width, g.height), range = g.ranges[group.y * strandTiles(size).x + group.x];
    if (range.x < range.y || any(id.xy >= size)) return;
    g.part0[id.xy] = 0.0, g.part1[id.xy] = 0.0, g.part2[id.xy] = 0.0, g.part3[id.xy] = 0.0, g.more[id.xy] = 0.0;
}

[shader("compute")]
[numthreads(kStrandTile * kStrandTile, 1, 1)]
void csLay(uint3 at : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 size = uint2(g.width, g.height), tiles = strandTiles(size);
    const uint tile = someTiles(g.ranges, size)[kSomeWords + at.x];
    const uint2 group = uint2(tile % tiles.x, tile / tiles.x), pixel = group * kStrandTile + uint2(lane % kStrandTile, lane / kStrandTile), range = g.ranges[tile];
    const SolidAsked standing = g.asked[pixel.y / kSolidTile * ((g.width + kSolidTile - 1u) / kSolidTile) + pixel.x / kSolidTile];
    const uint ask = standing.word;
    const bool inside = all(pixel < size);
    const uint own = hasSolids(ask) ? solidPlace(ask, pixel) : 0u;
    // Of each quarter the two halves: how near the solid thing's plane is in the pixel's middle, and how it leans.
    float4 solidA = 0.0, solidB = 0.0, rightA = 0.0, rightB = 0.0, downA = 0.0, downB = 0.0;
    if (range.x < range.y && inside && hasSolids(ask) && (ask & ASKS_SOLID) != 0u) {
        const SolidPixel its = { loadAligned<16>((uint4*)(g.solid + own)), loadAligned<16>((uint4*)(g.solid + own) + 1) };
        const SolidMoments it = momentsOf(its, standing);
        solidA = float4(it.near[0].xz, it.near[1].xz), solidB = float4(it.near[0].yw, it.near[1].yw);
        rightA = float4(it.right[0].xz, it.right[1].xz), rightB = float4(it.right[0].yw, it.right[1].yw), downA = float4(it.down[0].xz, it.down[1].xz), downB = float4(it.down[0].yw, it.down[1].yw);
    }
    float4 veil = 0.0, lets = 1.0;
    if (range.x < range.y && inside && hasSolids(ask) && (ask & ASKS_VEIL) != 0u) {
        const uint4 of = g.veil[own].of;
        [ForceUnroll] for (uint q = 0; q < 4u; ++q) {
            const float2 it = unpackHalf2(of[q]);
            veil[q] = it.x, lets[q] = it.y;
        }
    }
    const float2 middle = (float2(group) + 0.5) * float(kStrandTile), x = float2(pixel) + 0.5 - middle;
    float4 openA = 1.0, openB = 1.0, behind = 0.0, away = 0.0;
    float3 light[4] = { float3(0.0), float3(0.0), float3(0.0), float3(0.0) };
    float most = inside ? 1.0 : 0.0;
    gsTouch[lane][0] = 0u, gsTouch[lane][1] = 0u;
    if (lane < 2u) gsMoves[lane] = 0u, gsOpen[lane] = 0u, gsShut[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint turn = 0u;
    [loop] for (uint from = range.x; from < range.y; from += kAtOnce) {
        if (from + lane < range.y) setUp(g.pairs[from + lane].piece, lane, middle, turn);
        GroupMemoryBarrierWithGroupSync();
        if (lane == 0u) gsOpen[turn ^ 1u] = 0u, gsMoves[turn ^ 1u] = 0u;  // which nobody reads any more
        const bool moves = gsMoves[turn] != 0u;
        uint2 mine = uint2(gsTouch[lane][0], gsTouch[lane][1]);
        gsTouch[lane][0] = 0u, gsTouch[lane][1] = 0u;
        [loop] while (any(mine != 0u) && most > kClosed) {
            const uint i = mine.x != 0u ? firstbitlow(mine.x) : 32u + firstbitlow(mine.y);
            if (i < 32u) mine.x &= mine.x - 1u;
            else mine.y &= mine.y - 1u;
            const float4 wides = gsLaid[i].wide;
            float4 cover, wide, f, d, across;
            if (moves) {
                const float4 toX = x.x - gsLaid[i].atX, toY = x.y - gsLaid[i].atY, wayX = gsLaid[i].wayX, wayY = gsLaid[i].wayY, len = gsLaid[i].len, b = gsLaid[i].acrossB;
                across = gsLaid[i].acrossA, d = toY * wayX - toX * wayY;
                const float4 l = toX * wayX + toY * wayY;
                f = saturate(l / len), wide = lerp(wides.x, wides.y, f);
                cover = upTo4(d + 0.5 * wide, across, b) - upTo4(d - 0.5 * wide, across, b);
                if (any(cover > 0.0)) cover *= (upTo4(l, gsLaid[i].alongA, gsLaid[i].alongB) - upTo4(l - len, gsLaid[i].alongA, gsLaid[i].alongB)) * lerp(wides.z, wides.w, f);
            } else {
                const float2 to = x - float2(gsLaid[i].atX.x, gsLaid[i].atY.x), way = float2(gsLaid[i].wayX.x, gsLaid[i].wayY.x);
                const float a = gsLaid[i].acrossA.x, b = gsLaid[i].acrossB.x, len = gsLaid[i].len.x, e = to.y * way.x - to.x * way.y, l = dot(to, way), h = saturate(l / len), w = lerp(wides.x, wides.y, h);
                float has = upTo(e + 0.5 * w, a, b) - upTo(e - 0.5 * w, a, b);
                if (has > 0.0) has *= (upTo(l, gsLaid[i].alongA.x, gsLaid[i].alongB.x) - upTo(l - len, gsLaid[i].alongA.x, gsLaid[i].alongB.x)) * lerp(wides.z, wides.w, h);
                across = a, d = e, f = h, wide = w, cover = has;
            }
            if (all(cover <= 0.0)) continue;
            cover = clamp(cover, 0.0, 1.0);
            const float4 near = lerp(gsLaid[i].nearA, gsLaid[i].nearB, f), off = -clamp(d, -0.5 * wide - 0.5, 0.5 * wide + 0.5), asideX = -gsLaid[i].wayY * off, asideY = gsLaid[i].wayX * off;
            const float4 beforeA = solidA * clamp(1.0 + rightA * asideX + downA * asideY, 0.5, 2.0), beforeB = solidB * clamp(1.0 + rightB * asideX + downB * asideY, 0.5, 2.0);  // as solidBeside
            const float4 hasA = select(near >= beforeA, openA * cover, 0.0), hasB = select(near >= beforeB, openB * cover, 0.0);
            float4 has = 0.5 * (hasA + hasB);
            openA -= hasA, openB -= hasB, away += has / near;
            const bool4 under = near < veil;
            behind += select(under, has, 0.0);
            has *= select(under, lets, 1.0);
            // What of its width the pixel shows, from -1 to 1: more light comes from where its lamps' glints are.
            if (max(wides.x, wides.y) > 0.4) {
                const float along = 0.25 * dot(f, float4(1.0));
                const float2 e = lerp(sidesOf(gsLaid[i].sidesA), sidesOf(gsLaid[i].sidesB), along);
                const float4 r = 2.0 / max(wide, 1e-3), p = clamp((d - 0.5 * across) * r, -1.0, 1.0), q = clamp((d + 0.5 * across) * r, -1.0, 1.0);
                has *= max(1.0 + 1.5 * e.x * (p + q) + 2.5 * e.y * (p * p + p * q + q * q - 1.0), 0.0);
            }
            const float3 its = lerp(gsLaid[i].lightA, gsLaid[i].lightB, 0.25 * dot(f, float4(1.0)));
            [ForceUnroll] for (uint k = 0; k < 4u; ++k) light[k] += its * has[k];
            const float4 left = max(openA, openB);
            most = max(max(left.x, left.y), max(left.z, left.w));
        }
        if (most > kClosed) InterlockedOr(gsOpen[turn], 1u);
        else InterlockedOr(gsShut[lane >> 5], 1u << (lane & 31u));
        GroupMemoryBarrierWithGroupSync();
        if (gsOpen[turn] == 0u) break;
        turn ^= 1u;
    }
    if (!inside) return;
    const float4 has = 1.0 - 0.5 * (openA + openB);
    g.part0[pixel] = float4(min(light[0], 65024.0), has.x), g.part1[pixel] = float4(min(light[1], 65024.0), has.y);
    g.part2[pixel] = float4(min(light[2], 65024.0), has.z), g.part3[pixel] = float4(min(light[3], 65024.0), has.w);
    const float all_ = dot(has, float4(0.25));
    g.more[pixel] = float4(all_, 0.25 * dot(behind, float4(1.0)), 0.25 * min(dot(away, float4(1.0)), 65024.0), all_);
}
