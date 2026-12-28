// The light that comes to a place other than from its lamps: what surfaces send there, of their own and of all that comes to
// them, and what comes from the sky and a fill. The one form in which it is found, kept and read, whoever finds it
// (cpp/render/view3d/arrived.h says who may):
//
//     a lamp's light x its share, over the lamps  +  what is here  =  all the light at the place
//
// So a way that meets a lamp brings nothing, or its light and its highlight would count twice; and a reader of this does not
// read engine.sky_light beside it. It is scene-linear radiance (palladion/light_colour.slang), before exposure and look, and
// without the colour of the place itself: what stands under another paint gets the same.
//
//   matte   the mean over the half sphere by the cosine: times light/lamps.slang's evenLight().diffuse it is what the place scatters
//   gloss   the mean over the place's own lobe, for an alpha of kArrivedGlossy and more: times evenLight().mirrored what it
//           mirrors. What is more polished sends rays of its own in the frame, and what they meet reads this form there.
//   way     the mean radiance by sixteen cells of equal area of the half sphere. They only turn `matte` to another normal and
//           `gloss` to another eye, by their ratio, so that both are exact where they were found, whatever sixteen cells can tell.
//   close   the mean of one over the distance to what the ways meet: how fast the light changes with the place
//   near    one over the distance to the nearest thing that they have met: what `close` hardly tells of a chair's leg, whose shade is small
//
// All of it is about `axis`, the place's SMOOTH normal, in openFrame(axis): never a normal that an image leans, or neighbours could
// not stand for each other. A way under the plane of the triangle itself is no way for light: whoever finds it bends such a
// one up to the plane.
#pragma once
#include "half16.slang"
#include "surfaces.slang"
#include "palladion/radiance_word.slang"
#include "sky/parts.slang"

static const uint kArrivedSide = 4u, kArrivedWays = kArrivedSide * kArrivedSide, kArrivedWords = 12u;
static const float kArrivedGlossy = .25;
static const float kArrivedSharp = 16.0;  // a lobe narrower than a cell is read as wide as one, or it would step from cell to cell

struct Arrived {
    float3 matte, gloss;
    float4 lobe;    // that `gloss` is of: its way in the place's axes, and s of exp(s (d . way - 1)); s < 0: none was asked for
    float close, near;  // 0: nothing is met
    float3 way[kArrivedWays];
};

// ---- the cells --------------------------------------------------------------------------------------------------------------------
// Clarberg's square to a half sphere, equal areas to equal areas, turned so that the horizon is the square's edge.
float3 arrivedWay(float2 at) {  // `at` in the unit square; the way in the place's axes
    const float2 q = 2.0 * at - 1.0, e = float2(q.x + q.y, q.x - q.y) * .5;
    const float r = abs(e.x) + abs(e.y), turn = r > 0.0 ? 1.57079633 * abs(e.y) / r : 0.0, side = r * sqrt(max(2.0 - r * r, 0.0));
    return float3((e.x < 0.0 ? -side : side) * cos(turn), (e.y < 0.0 ? -side : side) * sin(turn), 1.0 - r * r);
}
float2 arrivedAt(float3 way) {
    const float r = sqrt(max(1.0 - way.z, 0.0)), along = r * atan2(abs(way.y), abs(way.x)) * .636619772;
    const float2 e = float2(way.x < 0.0 ? along - r : r - along, way.y < 0.0 ? -along : along);
    return saturate(float2(e.x + e.y, e.x - e.y) * .5 + .5);
}
uint arrivedCell(float3 way) {
    const uint2 c = min(uint2(arrivedAt(way) * float(kArrivedSide)), kArrivedSide - 1u);
    return c.y * kArrivedSide + c.x;
}
float3 cellWay(uint cell) { return arrivedWay((float2(cell % kArrivedSide, cell / kArrivedSide) + .5) / float(kArrivedSide)); }

// ---- finding it ------------------------------------------------------------------------------------------------------------------
// What a finder adds its ways to: any number of them by the cosine, and any by the lobe.
struct Arriving {
    float3 matte, gloss;
    float ways, share, close, near;
    float3 way[kArrivedWays];
    float seen[kArrivedWays];
    // A way taken in proportion to its cosine, in the place's axes; the light that comes by it, and how far off is what sends it (0: none does).
    [mutating] void byCosine(float3 way, float3 light, float far) {
        matte += light, ways += 1.0, close += far > 0.0 ? 1.0 / far : 0.0, near = max(near, far > 0.0 ? 1.0 / far : 0.0);
        cell(way, light);
    }
    // A way taken along the lobe, and what the surface mirrors of light by it over how likely it was: the mean of the three colours.
    [mutating] void byLobe(float3 way, float3 light, float mirrored) {
        gloss += light * mirrored, share += mirrored;
        cell(way, light);
    }
    [mutating] void cell(float3 to, float3 light) {
        const uint c = arrivedCell(to);
        way[c] += light, seen[c] += 1.0;
    }
    // `lobe` as Arrived's. A cell that no way fell in is as bright as all of them: black, it would be a hole to who turns to it.
    Arrived mean(float4 lobe) {
        Arrived o;
        o.matte = matte / max(ways, 1.0), o.close = close / max(ways, 1.0), o.near = near;
        o.gloss = share > 0.0 ? gloss / share : o.matte, o.lobe = share > 0.0 ? lobe : float4(0, 0, 1, -1);
        for (uint c = 0u; c < kArrivedWays; ++c) o.way[c] = seen[c] > 0.0 ? way[c] / seen[c] : o.matte;
        return o;
    }
};

// ---- reading it ------------------------------------------------------------------------------------------------------------------
// `axis` is the one it was found about. Cells of two places are never added up, for their axes differ: read each, and mix what they say.
float3 cellsByCosine(Arrived a, float3 n) {  // in the place's axes
    float3 sum = 0.0;
    float all = 0.0;
    for (uint c = 0u; c < kArrivedWays; ++c) {
        const float w = max(dot(cellWay(c), n), 0.0);
        sum += a.way[c] * w, all += w;
    }
    return sum / max(all, 1e-6);
}
float3 cellsByLobe(Arrived a, float4 lobe) {
    float3 sum = 0.0;
    float all = 0.0;
    for (uint c = 0u; c < kArrivedWays; ++c) {
        const float w = exp(min(lobe.w, kArrivedSharp) * (dot(cellWay(c), lobe.xyz) - 1.0));
        sum += a.way[c] * w, all += w;
    }
    return sum / max(all, 1e-20);
}
// From what the cells say then to what they say now. Not past what they can bear: a cell's grain over next to nothing would shine.
float3 arrivedTurned(float3 found, float3 then, float3 now) {
    const float some = .02 * max(max(max(then.r, then.g), then.b), max(max(now.r, now.g), now.b)) + 1e-12;
    return found * min((now + some) / (then + some), 8.0);
}
// What comes to a matte surface of normal `n` there.
float3 matteAt(Arrived a, float3 axis, float3 n) {
    if (dot(axis, n) > .9999) return a.matte;
    return arrivedTurned(a.matte, cellsByCosine(a, float3(0, 0, 1)), cellsByCosine(a, mul(openFrame(axis), n)));
}
// And to a lobe: its way in the world, and how sharp it is (along.slang's alongLobe).
float3 glossAt(Arrived a, float3 axis, float4 lobe) {
    const float4 now = float4(mul(openFrame(axis), lobe.xyz), lobe.w);
    if (a.lobe.w < 0.0) return cellsByLobe(a, now);
    return arrivedTurned(a.gloss, cellsByLobe(a, a.lobe), cellsByLobe(a, now));
}
// How wide a cell of n x n pixels is so far off: what stands nearer to a place than that has a shade that no cell can tell, and counts as if
// it stood there; or one ray that met the frame of a board beside it would be all that is known of the board.
float cellWidth(SurfaceCamera* c, uint n, float depth) { return float(n) * (c.perspective != 0.0 ? c.pixel * depth : c.pixel); }
// By how much a place stands for another, 1 to 0: how far apart they are against what is near, and how differently they face (Ward,
// Rubinstein and Clear 1988). `off`: at what sum of the two it says nothing any more, .2 say.
float standsFor(Arrived a, float3 apart, float3 axis, float3 other, float off) {
    return saturate(1.0 - (length(apart) * a.close + sqrt(max(1.0 - dot(axis, other), 0.0))) / off);
}

// ---- keeping it ------------------------------------------------------------------------------------------------------------------
// Twelve words:
//   0  matte, and 1 gloss: nine bits a colour and five of their exponent
//   2  close and near, a byte each by tenths of a doubling from 2^-12.7 up, 0: none; and the lobe's sharpness, a half
//   3  the lobe's way: nine bits an axis; then seven bits of `top`, the cells' brightest number, by halves of a stop from 2^-32 up; and
//      seven for who keeps it: which pixel of its own the place is, 1 and on, or 0: there is none
//   4  the cells, two in a word: the square root over `top`'s, 5, 6 and 5 bits
uint nearnessByte(float over) { return over > 0.0 ? uint(clamp(round(10.0 * log2(over)) + 128.0, 1.0, 255.0)) : 0u; }
float nearnessOf(uint kept) { return kept != 0u ? exp2((float(kept) - 128.0) * .1) : 0.0; }
float arrivedClose(uint third) { return nearnessOf(third & 255u); }
float arrivedNear(uint third) { return nearnessOf(third >> 8 & 255u); }
void packArrived(Arrived a, uint pixel, out uint w[kArrivedWords]) {
    float top = 0.0;
    for (uint c = 0u; c < kArrivedWays; ++c) top = max(top, max(max(a.way[c].r, a.way[c].g), a.way[c].b));
    const uint stop = top > 0.0 ? uint(clamp(ceil(2.0 * log2(top) - 1e-3) + 64.0, 0.0, 127.0)) : 0u;
    const float over = exp2(32.0 - .5 * float(stop));
    w[0] = packRadiance(a.matte), w[1] = packRadiance(a.gloss);
    w[2] = nearnessByte(a.close) | nearnessByte(a.near) << 8 | packHalf2(max(a.lobe.w, -1.0), 0.0) << 16;
    w[3] = octahedral(a.lobe.xyz, 9) | stop << 18 | pixel << 25;
    for (uint k = 0u; k < kArrivedWays; k += 2u) {
        const uint3 p = uint3(sqrt(saturate(a.way[k] * over)) * float3(31, 63, 31) + .5), q = uint3(sqrt(saturate(a.way[k + 1u] * over)) * float3(31, 63, 31) + .5);
        w[4u + k / 2u] = p.r | p.g << 5 | p.b << 11 | q.r << 16 | q.g << 21 | q.b << 27;
    }
}
uint arrivedPixel(uint fourth) { return fourth >> 25; }
// Which pixel of a cell of n x n its place is: the middle one if that has a surface that is lit, else the first of the others; by rows
// from 1, or 0: the cell has none.
uint arrivedPlace(DescriptorHandle<Texture2D<uint2>> k, DescriptorHandle<Texture2D<uint2>> s, uint2 size, uint n, uint2 cell) {
    for (uint i = 0u; i <= n * n; ++i) {
        const uint at = i == 0u ? n / 2u * n + n / 2u : i - 1u;
        const uint2 p = cell * n + uint2(at % n, at / n);
        if (all(p < size) && k.Load(int3(p, 0)).y >> 28 != 0u && isLit(s.Load(int3(p, 0)))) return at + 1u;
    }
    return 0u;
}
Arrived unpackArrived(uint w[kArrivedWords]) {
    Arrived o;
    o.matte = radianceOf(w[0]), o.gloss = radianceOf(w[1]);
    o.close = arrivedClose(w[2]), o.near = arrivedNear(w[2]), o.lobe = float4(fromOctahedral(w[3], 9), unpackHalf2(w[2] >> 16).x);
    const float top = exp2(.5 * float(w[3] >> 18 & 127u) - 32.0);
    for (uint k = 0u; k < kArrivedWays; ++k) {
        const uint two = w[4u + k / 2u] >> 16u * (k & 1u);
        const float3 r = float3(two & 31u, two >> 5 & 63u, two >> 11 & 31u) / float3(31, 63, 31);
        o.way[k] = r * r * top;
    }
    return o;
}
