// The clouds of a frame (scene::Cloud) as a kernel has them. What a cloud is made of stands in pictures, a grid's slices
// beside each other, each texel with its own slice's two numbers and the next one's, so that one look finds a place's:
//   form    how far a place lies below the cloud's surface (cloud_shape.slang), in billows, and how far outside, below 0, so
//           that a third of that is a way on which nothing begins; of a cloud of soft balls above 0 how thick it is, 0 to 1, and
//           below in cells
//   mood    how torn it is there, 0 round heads to 1 threads, and how thin, that as its square root
//   moved   of a cloud that grows: how far what is there has come from its place in the full-grown one, in cells; its own slice's
//   noise   the heads that stand on that, and what frays their edges (cloud_noise.slang), the same for all clouds
//   light   what the cloud's own mist sends on of the light that has been thrown about in it (cloud_light.slang), and how much of
//           that came from the suns; and below all these, of a frame with more than one cloud, each as a sun sees it: how much of
//           it lies on a line, from where to where, and what of light that is thrown about gets by there
//   reach   how much cloud lies between a place and each sun, as an optical depth
//
// A gas (smoke, steam) is a cloud of soft balls to whoever reads it, but its form stands in bricks, only where there is some, with a table
// before them (gas.slang).
#pragma once
#include "gas_bricks.slang"
[SpecializationConstant] const bool kGas = false;  // whether one of the frame's clouds may be a gas: the nodes of a frame without one are others (bodies.h)
struct Cloud {
    float4 own[3];    // rows: from the view's world to its grid's cells, of which the first begins at 0
    float3 colour;    // what of the light that falls on it a throw leaves; of a cloud that no lamp lights, the light it sends
    float thick;      // what a metre of it takes, where it is thickest
    uint3 cells;
    uint perRow;      // slices beside each other in the picture that holds the grid
    uint2 at;         // where they begin there
    float billows;    // of its billows, the largest heads that its form hasn't, a cell is so many long; 0: a cloud of soft balls
    uint moods;       // 1: `mood` has something to say; 2: `moved` has; 4: a gas, whose table begins at `at`, `perRow` of its slices beside each other; from the fifth bit on which lamps leave it out; and from the 17th how many cells of its shape a side are one of its light
    float3 seed;      // of a gas: the cells from the last multiple of its longest brick to where the grid begins
    float level;      // what light's 1 stands for; 0: no lamp lights it
    uint3 lit;        // the cells of its light's grid
    uint litPerRow;
    uint2 litAt;
    uint suns;        // reach: as many grids below each other, litRows apart
    uint litRows;
    float soft;       // over how many billows below its surface it comes to its whole thickness
    float floor;      // where all of it ends below, in cells
    uint others, othersAt;  // how many clouds stand between it and a sun, and where the first of those is told
};
struct SliceGrid {
    uint3 cells;
    uint perRow;
    uint2 at;
    // Where the place g, in cells, is in the picture, in texels; and how far it is on to the next slice.
    float2 place(float3 g, out float t) {
        const float z = clamp(g.z - 0.5, 0.0, float(cells.z) - 1.0), k = floor(z);
        const uint a = uint(k);
        t = z - k;
        // A hair inside: right on the last texel's middle the sampler also asks the one beyond, of which nobody says what it is.
        return clamp(g.xy, 0.504, float2(cells.xy) - 0.504) + float2(at + cells.xy * uint2(a % perRow, a / perRow));
    }
    // The same for a picture whose texels have their own slice's numbers alone: the next one's place too.
    float2 place(float3 g, out float t, out float2 next) {
        const float2 p = place(g, t);
        const uint a = uint(clamp(g.z - 0.5, 0.0, float(cells.z) - 1.0)), b = min(a + 1u, cells.z - 1u);
        next = p + float2(float(b % perRow) - float(a % perRow), float(b / perRow) - float(a / perRow)) * float2(cells.xy);
        return p;
    }
};
SliceGrid shapeGrid(Cloud c) { return {c.cells, c.perRow, c.at}; }
SliceGrid lightGrid(Cloud c) { return {c.lit, c.litPerRow, c.litAt}; }
float litCell(Cloud c) { return float(c.moods >> 16u); }
// Whether the k-th lamp leaves a cloud out, which is then in nobody's way to it either: its suns' bits, then its panels'.
bool leavesOut(Cloud c, uint k) { return (c.moods >> (4u + k) & 1u) != 0u; }
float3 lightPlace(Cloud c, float3 g) { return (g - 0.5 * float3(c.cells)) / litCell(c) + 0.5 * float3(c.lit); }  // both grids have one middle
float3 shapePlace(Cloud c, float3 l) { return (l - 0.5 * float3(c.lit)) * litCell(c) + 0.5 * float3(c.cells); }
float3 cloudPlace(Cloud c, float3 world) { const float4 p = float4(world, 1.0); return float3(dot(c.own[0], p), dot(c.own[1], p), dot(c.own[2], p)); }
float3 cloudWay(Cloud c, float3 way) { return float3(dot(c.own[0].xyz, way), dot(c.own[1].xyz, way), dot(c.own[2].xyz, way)); }

// The noise: two tiles of so many texels a side, their slices in rows, each with a rim of one texel for the mix across the tile's
// end. The first has mist that is torn, soft and hard (cloudBillows). Below it stands the second, heads of one size, CLOUD_HEADS a
// side, of each place how high one stands there and the way to its middle: whoever puts them on a surface knows where that
// faces then, and can put smaller ones on them. That is what a growing cloud is, at every size. Heads of all sizes that are
// added up on the first surface instead stand beside each other like the teeth of a saw.
static const uint CLOUD_TILE = 128u, CLOUD_TILES_ACROSS = 16u, CLOUD_RIM = CLOUD_TILE + 2u, CLOUD_ROWS = CLOUD_RIM * (CLOUD_TILE / CLOUD_TILES_ACROSS), CLOUD_HEADS = 6u;
static const float2 kCloudNoiseTexel = 1.0 / float2(float(CLOUD_RIM * CLOUD_TILES_ACROSS), float(2u * CLOUD_ROWS));
static const float kHigh = 1.0, kLower = 0.88;  // how high the largest heads may stand, for their size; and each smaller size, of that
static const float kHeadsMean = 0.51;  // of that, on the mean
static const float kTornSoft = 8.0, kDownSoft = 2.2;  // over how much more depth it comes to its whole thickness where it is torn, and at its base
static const float kFray = 0.22;       // in billows: how far the last unevenness goes
static const float kRagged = 1.5, kKept = 0.4;  // where it is torn, for the depth over which it gets thick: how deep holes go in, and what of that stands out as rags
static const float kDownFray = 0.5;    // of the last unevenness and of the heads: how much there is at its base
static const float kFrayed = 3.0, kRags = 27.0;  // the billows a tile of either is long
static const float kLow = 4.0;         // and in billows: as high its base reaches
static const float kBare = 0.25, kBusy = 1.15, kQuiet = 48.0;  // how much of the smaller heads some domes have, and the others, of kHigh; and the billows a tile of that is long
static const float kFine = 0.05;       // in billows: there is nothing smaller
static const float kFree = 0.35;       // of a way that the form or the noise says is far: how much of it is safe
float2 cloudBillows(DescriptorHandle<Texture2D<float4>> noise, DescriptorHandle<SamplerState> linear, float3 p) {  // p in tiles
    p = frac(p) * float(CLOUD_TILE);
    const float z = p.z - 0.5, k = floor(z);
    const uint a = uint(int(k) + int(CLOUD_TILE)) % CLOUD_TILE;
    const float2 at = p.xy + 1.0 + float2(uint2(a % CLOUD_TILES_ACROSS, a / CLOUD_TILES_ACROSS) * CLOUD_RIM);
    const float4 v = noise.SampleLevel(linear, at * kCloudNoiseTexel, 0.0);
    return lerp(v.xy, v.zw, z - k);
}
// At p, in tiles: how high a head stands there, 0 to 1, and the way to its middle, in heads.
float4 cloudHeads(DescriptorHandle<Texture2D<float4>> noise, DescriptorHandle<SamplerState> linear, float3 p) {
    p = frac(p) * float(CLOUD_TILE);
    const float z = p.z - 0.5, k = floor(z);
    const uint a = uint(int(k) + int(CLOUD_TILE)) % CLOUD_TILE, b = (a + 1u) % CLOUD_TILE;
    const float2 at = p.xy + 1.0 + float2(0.0, float(CLOUD_ROWS));
    const float4 v = lerp(noise.SampleLevel(linear, (at + float2(uint2(a % CLOUD_TILES_ACROSS, a / CLOUD_TILES_ACROSS) * CLOUD_RIM)) * kCloudNoiseTexel, 0.0),
                          noise.SampleLevel(linear, (at + float2(uint2(b % CLOUD_TILES_ACROSS, b / CLOUD_TILES_ACROSS) * CLOUD_RIM)) * kCloudNoiseTexel, 0.0), z - k);
    return float4(v.x, v.yzw * 2.0 - 1.0);
}
// How busy a cloud is about p, in billows, 0 to 1: here a dome is bare, there it is all small heads.
float cloudBusy(DescriptorHandle<Texture2D<float4>> noise, DescriptorHandle<SamplerState> linear, float3 p) {
    return lerp(kBare / kBusy, 1.0, smoothstep(0.3, 0.7, cloudBillows(noise, linear, p / kQuiet + float3(0.9, 0.35, 0.55)).x));
}
// A place that lies `under` a surface which faces `out` there: the same once heads of a size stand on it. `high`: how high for
// their size; `rise`: of that, where the surface was; `seen`, 0 to 1: how much of them is; `drawn`: along it p has them drawn out.
// All lengths as p's.
void cloudGrow(DescriptorHandle<Texture2D<float4>> noise, DescriptorHandle<SamplerState> linear, float3 p, inout float under, inout float3 out,
               float size, float high, float rise, float seen, float3 drawn, uint which) {
    const float3 on = p + out * clamp(under, -size, 0.2 * size);  // where on that surface; from a little below on, what lies there has its own
    const float4 h = cloudHeads(noise, linear, on / (size * float(CLOUD_HEADS)) + float3(0.37, 0.71, 0.13) * float(which));
    under += (lerp(kHeadsMean, h.x, seen) - rise) * high * size;
    float3 slope = h.yzw * (2.0 * high * seen);
    slope -= drawn * dot(slope, drawn), slope -= out * dot(slope, out);
    const float3 now = normalize(out - slope);
    under *= max(dot(out, now), 0.5), out = now;
}
// A cloud's edge isn't of one kind. Where it grows (0) it is all round heads; where it has stopped (1) it dries out: the air eats
// holes into it, deeper the wider its edge is, until rags are left.
float cloudRound(float torn) { return 1.0 - smoothstep(0.0, 0.45, torn); }
float cloudThreads(float torn) { return smoothstep(0.1, 0.6, torn); }
// How much of it is its base there, which is flat and dark: at such a height above where it ends, and as it faces down.
float cloudBase(float billows, float facing) { return smoothstep(0.1, -0.6, facing) * (1.0 - smoothstep(0.5 * kLow, kLow, billows)); }
// How much one sees of heads of a size, where what is `wide` is as small as one sees.
float cloudSeen(float wide, float size) { return saturate(2.0 - 2.5 * wide / size); }
struct CloudShapes {
    float2 one;       // 1 / the grids' size
    DescriptorHandle<Texture2D<float2>> form;
    DescriptorHandle<Texture2D<float4>> mood, noise;
    DescriptorHandle<SamplerState> linear;
    DescriptorHandle<Texture2D<float4>> moved;
    // Of a gas: whether the place g lies in a brick, and where in the picture that is; or how many cells it is at the least to one.
    bool inBrick(Cloud c, float3 g, out float2 at, out float t, out float cells) {
        g = clamp(g, 0.0, float3(c.cells)), at = float2(0.0), t = 0.0;
        const uint3 b = min(uint3(g), c.cells - 1u) / GAS_SIDE, group = b / GAS_GROUP, n = (c.cells / GAS_SIDE + GAS_GROUP - 1u) / GAS_GROUP;
        const float2 top = form.Load(int3(int2(c.at + uint2(group.z % c.perRow, group.z / c.perRow) * n.xy + group.xy), 0));
        const float2 word = top.x < 0.0 ? top : form.Load(int3(int2(gasBlock(uint2(top), b % GAS_GROUP)), 0));
        if (word.x < 0.0) {
            const float wide = float(top.x < 0.0 ? GAS_SIDE * GAS_GROUP : GAS_SIDE);
            const float3 in = g - floor(g / wide) * wide, side = min(in, wide - in);
            cells = wide * (-word.x - 1.0) + max(min(side.x, min(side.y, side.z)), 0.0);
            return false;
        }
        const uint x = uint(word.x);
        cells = float(1u << (x >> 6u));  // as long as its own are
        const float3 wide = cells * float(GAS_SIDE), before = floor((float3(b * GAS_SIDE) + c.seed) / wide) * wide - c.seed;  // a coarse one begins before the blocks do
        const float3 q = (g - before) / cells;
        const float k = floor(q.z + 0.5);
        t = q.z + 0.5 - k, at = float2(float(x & 63u), word.y) * float2(GAS_TILE) + float2(k * float(GAS_TILE.y) + q.x, q.y) + 1.0;
        return true;
    }
    float free(Cloud c, float3 g) {  // on how many cells from there nothing begins; 0: something may
        if (kGas && (c.moods & 4u) != 0u) {
            float2 at;
            float t, cells;
            return inBrick(c, g, at, t, cells) ? 0.0 : cells;
        }
        float t;
        const float2 v = form.SampleLevel(linear, shapeGrid(c).place(g, t) * one, 0.0);
        return max(-lerp(v.x, v.y, t), 0.0) * kFree * (c.billows != 0.0 ? 1.0 / c.billows : 1.0);
    }
    // At the place g: how thick it is, 0 to 1; and on how many cells from there that stays so, about. `wide`: as small, in cells,
    // as one looks.
    float2 look(Cloud c, float3 g, float wide) {
        if (kGas && (c.moods & 4u) != 0u) {
            float2 at;
            float t, cells;
            if (!inBrick(c, g, at, t, cells)) return float2(0.0, cells);
            const float2 v = form.SampleLevel(linear, at * one, 0.0);
            return float2(lerp(v.x, v.y, t), cells);
        }
        float t;
        const float2 at = shapeGrid(c).place(g, t) * one, v = form.SampleLevel(linear, at, 0.0);
        const float q = lerp(v.x, v.y, t), billow = c.billows != 0.0 ? 1.0 / c.billows : 1.0;
        if (!(q > 0.0)) return float2(0.0, -q * kFree * billow);
        if (c.billows == 0.0) return float2(q, 0.0);
        float torn = 0.0, thin = 1.0;
        if ((c.moods & 1u) != 0u) {
            const float4 m = mood.SampleLevel(linear, at, 0.0);
            torn = lerp(m.x, m.z, t), thin = lerp(m.y, m.w, t), thin *= thin;
        }
        const float heads = kBusy * kHigh * kLower * kLower * kLower * cloudRound(torn), threads = cloudThreads(torn);
        const float most = c.soft * (1.0 + kTornSoft * torn * torn), eaten = (1.0 + 0.5 * kLower) * heads + kFray * (1.0 - threads) + kDownSoft * most * (1.0 + kRagged * (1.0 - kKept) * threads);
        if (q > eaten) return float2(thin, (q - eaten) * kFree * billow);
        // The heads of the form get smaller ones on them. None stands farther out than the form.
        const float2 x = form.SampleLevel(linear, at + float2(one.x, 0.0), 0.0), y = form.SampleLevel(linear, at + float2(0.0, one.y), 0.0);
        const float3 in = float3(lerp(x.x, x.y, t) - q, lerp(y.x, y.y, t) - q, v.y - v.x) * billow;
        const float steep = max(length(in), 1e-6);
        float under = q / max(steep, 1.0);
        float3 out = -in / steep, p = g;
        if ((c.moods & 2u) != 0u) {
            float2 next;
            const float2 of = shapeGrid(c).place(g, t, next);
            p -= lerp(moved.SampleLevel(linear, of * one, 0.0).xyz, moved.SampleLevel(linear, next * one, 0.0).xyz, t);
        }
        p = p * c.billows + c.seed, wide *= c.billows;
        const float down = cloudBase((g.z - c.floor) * c.billows, out.z), high = heads * cloudBusy(noise, linear, p) * lerp(1.0, kDownFray, down), one = cloudSeen(wide, 1.0), two = cloudSeen(wide, 0.5), last = cloudSeen(wide, 0.25);
        if (one > 0.0) cloudGrow(noise, linear, p, under, out, 1.0, high, 1.0, one, float3(0), 3u);
        else under -= (1.0 - kHeadsMean) * high;
        if (two > 0.0) cloudGrow(noise, linear, p, under, out, 0.5, kLower * high, 1.0, two, float3(0), 4u);
        else under -= 0.5 * (1.0 - kHeadsMean) * kLower * high;
        const float soft = most * lerp(1.0, kDownSoft, down), uneven = kFray * lerp(1.0, kDownFray, down) * (1.0 - threads), ragged = kRagged * soft * threads;
        const float fray = 0.5 * uneven + kKept * ragged;  // as far it may stand out
        if (under <= -fray) return float2(0.0, -(under + fray) * kFree * billow);
        if (last > 0.0) {
            const float2 b = cloudBillows(noise, linear, p / kFrayed);
            under -= ((0.5 - b.x) * uneven + 0.4 * (1.0 - b.y - kKept) * ragged) * last;
        }
        if (threads > 0.0) {  // holes between shreds that eddies have pulled about; and small ones that leave threads
            float3 q = p / kRags + float3(0.21, 0.43, 0.65);
            const float2 eddy = cloudBillows(noise, linear, 0.6 * q + float3(0.7, 0.1, 0.3)) - 0.5;
            q += 0.25 * float3(eddy, eddy.x + eddy.y);
            under -= 0.6 * (cloudBillows(noise, linear, q).y - kKept) * ragged;
        }
        return float2(thin * smoothstep(0.0, soft, under), max(under - soft - fray, 0.0) * kFree * billow);
    }
};

// What a droplet does with light: how it is thrown, by the moments of two lobes, a narrow one and a wide one with some of it
// thrown back (Draine's). kThrown: its mean cosine.
static const float kNarrow = 0.93, kWide = 0.58, kBack = 25.0, kThrown = 0.84087;
float3 cloudTaken(Cloud c) { return 1.0 - c.colour * kThrown; }  // what a line loses for each optical depth, if what goes on nearly as it came isn't lost

// The lamps, the sky and the fill as clouds have them, all in units of Cloud.level.
static const uint kSuns = 2u;
struct CloudLamps {
    float3 overhead; uint suns;
    float3 horizon; uint panels;
    float3 ground; uint pad0;
    float3 fill; uint pad1;
    float3 lean; uint pad2;       // of the fill: more from there
    float4 sunAt[2];              // toward it
    float4 sunLight[2];           // what falls on a surface that faces it
    float4 panelAt[4];            // its middle; and its area over pi
    float4 panelWay[4];           // where it faces; and 1 where it shines on both sides, and of a ball 3 more than the cosine of its cone's rim
    float4 panelLight[4];         // what a surface at the distance 1 before it gets; and of a ball the cosine to which its cone is even
    // How much of a panel's light goes the way d from it.
    float shines(uint k, float3 d) {
        const float cosine = dot(d, panelWay[k].xyz), sides = panelWay[k].w;
        if (sides <= 1.0) return sides != 0.0 ? abs(cosine) : max(cosine, 0.0);
        const float outer = sides - 3.0, t = outer <= -1.0 ? 1.0 : saturate((cosine - outer) / max(panelLight[k].w - outer, 1e-6));
        return t * t * (3.0 - 2.0 * t);
    }
    float3 sky(float3 d) { return max((d.z > 0.0 ? lerp(horizon, overhead, d.z) : ground) + fill * (1.0 + 1.5 * dot(lean, d)), 0.0); }
    // What comes from all round there, as a droplet hardly blurs it: the sky's mean and its first moment.
    float3 round(float3 d) {
        const float3 mean = 0.25 * (horizon + overhead) + 0.5 * ground, rise = 0.25 * horizon + 0.5 * overhead - 0.75 * ground;
        return max(mean + rise * d.z + fill * (1.0 + 1.5 * dot(lean, d)), 0.0);
    }
};
// A cloud that stands in others' light, for one sun: from the view's world to its picture as that sun sees it, in texels, and
// away from the sun, in cells of its light's grid.
struct CloudCast { float4 to[3]; uint2 at, size; };
struct CloudShade {
    float2 depth;  // toward each sun
    float2 soft;   // what of light that is thrown about on that way comes, 0 to 1
};
// What the clouds between a place and the suns take of their light. `of`: which, one after the other, twice as much and 1 for the second sun.
CloudShade cloudOthers(DescriptorHandle<Texture2D<float4>> light, DescriptorHandle<SamplerState> linear, float2 lit, CloudCast* casts, uint* of, uint many, float3 world) {
    CloudShade o = {float2(0.0), float2(1.0)};
    [loop] for (uint k = 0u; k < many; ++k) {
        CloudCast* c = casts + (of[k] >> 1u);
        const uint sun = of[k] & 1u;
        const float4 p = float4(world, 1.0), row[3] = {c->to[0], c->to[1], c->to[2]};
        const float2 size = float2(c->size), at = float2(dot(row[0], p), dot(row[1], p));
        if (any(at <= 0.0) || any(at >= size)) continue;
        const float4 v = light.SampleLevel(linear, (float2(c->at) + clamp(at, 0.504, size - 0.504)) * lit, 0.0);
        const float past = saturate((dot(row[2], p) - v.y) / max(v.z - v.y, 1e-3));  // within it: as if it were as thick everywhere
        o.depth[sun] += v.x * past, o.soft[sun] *= lerp(1.0, v.w, past);
    }
    return o;
}
// Where cloud_noise.slang's table has what a sun's light sends toward the eye: at an angle, by its cosine, and an optical depth.
float2 cloudSentAt(float cosine, float depth) {
    return (float2(sqrt(acos(clamp(cosine, -1.0, 1.0)) / 3.14159265) * 255.0, pow(min(depth, 150.0) / 150.0, 1.0 / 3.0) * 159.0) + 0.5) / float2(256.0, 160.0);
}
