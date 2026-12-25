// The clouds of a frame (scene::Cloud) as a kernel has them. What a cloud is made of stands in pictures, a grid's slices
// beside each other, each texel with its own slice's two numbers and the next one's, so that one look finds a place's:
//   form    how far a place lies below the cloud's surface (cloud_shape.slang), in billows, and how far outside, below 0, so
//           that a third of that is a way on which nothing begins; of a cloud of soft balls above 0 how thick it is, 0 to 1, and
//           below in cells
//   mood    how torn it is there, 0 round heads to 1 threads, and how thin, that as its square root
//   moved   of a cloud that grows: how far what is there has come from its place in the full-grown one, in cells; its own slice's
//   noise   what eats billows into that and frays their edges (cloud_noise.slang), the same for all clouds
//   light   what the cloud's own mist sends on of the light that has been thrown about in it (cloud_light.slang)
//   reach   how much cloud lies between a place and each sun, as an optical depth
#pragma once
struct Cloud {
    float4 own[3];    // rows: from the view's world to its grid's cells, of which the first begins at 0
    float3 colour;    // what of the light that falls on it a throw leaves; of a cloud that no lamp lights, the light it sends
    float thick;      // what a metre of it takes, where it is thickest
    uint3 cells;
    uint perRow;      // slices beside each other in the picture that holds the grid
    uint2 at;         // where they begin there
    float tile;       // tiles of the noise that a cell is long; 0: a cloud of soft balls
    uint moods;       // 1: `mood` has something to say; 2: `moved` has; and four times how many cells of its shape a side are one of its light
    float3 seed;
    float level;      // what light's 1 stands for; 0: no lamp lights it
    uint3 lit;        // the cells of its light's grid
    uint litPerRow;
    uint2 litAt;
    uint suns;        // reach: as many grids below each other, litRows apart
    uint litRows;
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
float litCell(Cloud c) { return float(c.moods >> 2u); }
float3 lightPlace(Cloud c, float3 g) { return (g - 0.5 * float3(c.cells)) / litCell(c) + 0.5 * float3(c.lit); }  // both grids have one middle
float3 shapePlace(Cloud c, float3 l) { return (l - 0.5 * float3(c.lit)) * litCell(c) + 0.5 * float3(c.cells); }
float3 cloudPlace(Cloud c, float3 world) { const float4 p = float4(world, 1.0); return float3(dot(c.own[0], p), dot(c.own[1], p), dot(c.own[2], p)); }
float3 cloudWay(Cloud c, float3 way) { return float3(dot(c.own[0].xyz, way), dot(c.own[1].xyz, way), dot(c.own[2].xyz, way)); }

// The noise: a tile of so many texels a side, its slices in rows, each with a rim of one texel for the mix across the tile's end.
static const uint CLOUD_TILE = 128u, CLOUD_TILES_ACROSS = 16u, CLOUD_RIM = CLOUD_TILE + 2u;
static const float2 kCloudNoiseTexel = 1.0 / float2(float(CLOUD_RIM * CLOUD_TILES_ACROSS), float(CLOUD_RIM * (CLOUD_TILE / CLOUD_TILES_ACROSS)));
// In billows, of which a tile has four: how deep the large ones are eaten in, and the small ones after them; over what depth it
// comes to its whole thickness; and how much finer the small ones are.
static const float kEat = 1.3, kFray = 0.25, kSoft = 0.08, kTornSoft = 7.0, kFiner = 6.13;
static const float kFrayMean = 0.4;    // of the small ones, where they aren't seen
static const float kFrayWide = 0.039;  // and how much softer an edge is without them
static const float kFree = 0.35;       // of a way that the form or the noise says is far: how much of it is safe
float2 cloudBillows(DescriptorHandle<Texture2D<float4>> noise, DescriptorHandle<SamplerState> linear, float3 p) {  // p in tiles
    p = frac(p) * float(CLOUD_TILE);
    const float z = p.z - 0.5, k = floor(z);
    const uint a = uint(int(k) + int(CLOUD_TILE)) % CLOUD_TILE;
    const float2 at = p.xy + 1.0 + float2(uint2(a % CLOUD_TILES_ACROSS, a / CLOUD_TILES_ACROSS) * CLOUD_RIM);
    const float4 v = noise.SampleLevel(linear, at * kCloudNoiseTexel, 0.0);
    return lerp(v.xy, v.zw, z - k);
}
struct CloudShapes {
    float2 one;       // 1 / the grids' size
    DescriptorHandle<Texture2D<float2>> form;
    DescriptorHandle<Texture2D<float4>> mood, noise;
    DescriptorHandle<SamplerState> linear;
    DescriptorHandle<Texture2D<float4>> moved;
    float free(Cloud c, float3 g) {  // on how many cells from there nothing begins; 0: something may
        float t;
        const float2 v = form.SampleLevel(linear, shapeGrid(c).place(g, t) * one, 0.0);
        return max(-lerp(v.x, v.y, t), 0.0) * kFree * (c.tile != 0.0 ? 0.25 / c.tile : 1.0);
    }
    float2 billows(float3 p) { return cloudBillows(noise, linear, p); }
    // At the place g: how thick it is, 0 to 1; and on how many cells from there that stays so, about. `fine`, 0 to 1: how much of
    // the small billows is seen from as far as one looks.
    float2 look(Cloud c, float3 g, float fine) {
        float t;
        const float2 at = shapeGrid(c).place(g, t) * one, v = form.SampleLevel(linear, at, 0.0);
        const float q = lerp(v.x, v.y, t), billow = c.tile != 0.0 ? 0.25 / c.tile : 1.0;
        if (!(q > 0.0)) return float2(0.0, -q * kFree * billow);
        if (c.tile == 0.0) return float2(q, 0.0);
        float torn = 0.0, thin = 1.0;
        if ((c.moods & 1u) != 0u) {
            const float4 m = mood.SampleLevel(linear, at, 0.0);
            torn = lerp(m.x, m.z, t), thin = lerp(m.y, m.w, t), thin *= thin;
        }
        const float soft = kSoft * (1.0 + kTornSoft * torn * torn);
        if (q > kEat + kFray + soft + kFrayWide) return float2(thin, (q - kEat - kFray - soft) * kFree * billow);
        // Billows stand on its surface: a place asks for the one that is over it there, so that none comes off. Threads don't.
        const float2 x = form.SampleLevel(linear, at + float2(one.x, 0.0), 0.0), y = form.SampleLevel(linear, at + float2(0.0, one.y), 0.0);
        const float3 in = float3(lerp(x.x, x.y, t) - q, lerp(y.x, y.y, t) - q, v.y - v.x);
        float3 from = g - in * (min(q, kEat + kFray) * billow * (1.0 - torn) / max(length(in), 1e-6));
        if ((c.moods & 2u) != 0u) {
            float2 next;
            const float2 of = shapeGrid(c).place(g, t, next);
            from -= lerp(moved.SampleLevel(linear, of * one, 0.0).xyz, moved.SampleLevel(linear, next * one, 0.0).xyz, t);
        }
        const float3 p = from * c.tile + c.seed;
        const float2 a = billows(p);
        float e = kEat * lerp(1.0 - a.x, a.y, torn);
        if (q <= e - kFrayWide) return float2(0.0, (e - kFrayWide - q) * kFree * billow);
        if (fine > 0.0 && q < e + kFray + soft + kFrayWide) {
            const float3 turned = float3(0.36 * p.x + 0.48 * p.y - 0.8 * p.z, -0.8 * p.x + 0.6 * p.y, 0.48 * p.x + 0.64 * p.y + 0.6 * p.z);
            const float2 b = billows(turned * kFiner + float3(0.37, 0.11, 0.71));
            e += kFray * lerp(kFrayMean, lerp(1.0 - b.x, b.y, torn), fine);
        } else {
            e += kFray * kFrayMean;
        }
        const float wide = kFrayWide * (1.0 - fine);
        return float2(thin * saturate((q - e + wide) / (soft + 2.0 * wide)), 0.0);
    }
};
// Where the small billows are as small as what one sees of it, `cells` wide, they fade.
float cloudFine(Cloud c, float cells) { return smoothstep(0.0, 1.0, (4.0 - cells * c.tile * kFiner * 32.0) / 3.0); }

// What a droplet does with light: how it is thrown, by the moments of two lobes, a narrow one and a wide one with some of it
// thrown back (Draine's). kThrown: its mean cosine.
static const float kNarrow = 0.93, kWide = 0.58, kBack = 25.0, kThrown = 0.84087;
float3 cloudTaken(Cloud c) { return 1.0 - c.colour * kThrown; }  // what a line loses for each optical depth, if what goes on nearly as it came isn't lost

// The lamps, the sky and the fill as clouds have them, all in units of Cloud.level.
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
};
// Where cloud_noise.slang's table has what a sun's light sends toward the eye: at an angle, by its cosine, and an optical depth.
float2 cloudSentAt(float cosine, float depth) {
    return (float2(sqrt(acos(clamp(cosine, -1.0, 1.0)) / 3.14159265) * 255.0, pow(min(depth, 150.0) / 150.0, 1.0 / 3.0) * 159.0) + 0.5) / float2(256.0, 160.0);
}
