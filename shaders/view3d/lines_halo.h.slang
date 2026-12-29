// The light round lines that glow (engine.lines.halo, cpp's lines_halo.h), as whoever lays it over a picture reads it: of the whole shutter, on a grid
// whose cells are some pixels wide, for the light is softer than those.
#pragma once
struct HaloAt {  // cpp's abi::HaloAt
    float2 from;      // where the grid begins, px of the picture that is asked about
    float2 perCell;   // one over how many cells it has
    float perPixel;   // and how many go into a pixel
    float pad;
    DescriptorHandle<Texture2D<float4>> light;  // what a pixel gets of it all, nobody standing before it
    DescriptorHandle<Texture2D<float4>> where;  // up to which nearness a thing leaves half of it to be seen, one over the distance along the view, and over how much more
                                                // or less that goes; and how far off the lines are that it comes from, px to the right and down from the cell's middle
    DescriptorHandle<SamplerState> between;
};
static const uint HALO_WORDS = 6u;  // of 8 bytes, which it takes
static const float kLeastLight = 1.0 / 16384.0;  // what is less is none: nobody asks what hides it (lines_halo_asks.slang), and nobody shows it
// Its fields, in their order, for a pushed block: there a struct with handles in it is laid out otherwise on Metal.
#define HALO_AT_FIELDS float2 haloFrom, haloPerCell; float haloPerPixel, haloPad; DescriptorHandle<Texture2D<float4>> haloLight_, haloWhere_; DescriptorHandle<SamplerState> haloBetween;
#define HALO_AT(g) { g.haloFrom, g.haloPerCell, g.haloPerPixel, 0.0, g.haloLight_, g.haloWhere_, g.haloBetween }

// By the cubic B-spline through the sixteen cells about a place: four looks between texels.
float3 cubicOf(DescriptorHandle<Texture2D<float4>> of, DescriptorHandle<SamplerState> between, float2 at, float2 least, float2 most, float2 perTexel) {
    const float2 u = at - 0.5, i = floor(u), f = u - i, g = 1.0 - f;
    const float2 w0 = g * g * g * (1.0 / 6.0), w3 = f * f * f * (1.0 / 6.0), w1 = 2.0 / 3.0 - 0.5 * f * f * (2.0 - f), w2 = 1.0 - w0 - w1 - w3;
    const float2 a = w0 + w1, b = w2 + w3, p = clamp(i - 0.5 + w1 / a, least, most) * perTexel, q = clamp(i + 1.5 + w3 / b, least, most) * perTexel;
    return a.y * (a.x * of.SampleLevel(between, p, 0.0).rgb + b.x * of.SampleLevel(between, float2(q.x, p.y), 0.0).rgb) +
           b.y * (a.x * of.SampleLevel(between, float2(p.x, q.y), 0.0).rgb + b.x * of.SampleLevel(between, q, 0.0).rgb);
}
float3 haloLight(HaloAt h, float2 place) {
    return cubicOf(h.light, h.between, (place - h.from) * h.perPixel, float2(0.5), 1.0 / h.perCell - 0.5, h.perCell);
}
float4 haloWhere(HaloAt h, float2 place) {
    const float2 u = (place - h.from) * h.perPixel - 0.5, f = frac(u), last = 1.0 / h.perCell - 1.0;
    const int2 a = int2(clamp(floor(u), 0.0, last)), b = int2(clamp(floor(u) + 1.0, 0.0, last));
    return lerp(lerp(h.where.Load(int3(a, 0)), h.where.Load(int3(b.x, a.y, 0)), f.x), lerp(h.where.Load(int3(a.x, b.y, 0)), h.where.Load(int3(b, 0)), f.x), f.y);
}

// How a thing leans at a pixel, where the light comes from beside it: by what share of itself it is nearer for each px to the right and down; and by how much that
// changes there, for what is round goes another way than it leans. `near`: how near it is there, and `beside`: `by` px to the right, to the left, down and up, 0 where
// nothing is. Of the two sides the one on which it leans less, for what is round leans ever more towards its rim and ends there; and so what is made of flat pieces
// does not show them. `own`: as its own plane does, for what is no wider than that.
float haloAside(HaloAt h) { return round(clamp(3.0 / h.perPixel, 3.0, 12.0)); }
float4 haloLean(float near, float4 beside, float by, float2 own) {
    const bool4 is = abs(beside - near) < 0.1 * near;
    const float4 leans = (beside - near) / (by * max(near, 1e-20)) * float4(1.0, -1.0, 1.0, -1.0);
    const float2 a = select(is.xz, leans.xz, select(is.yw, leans.yw, own)), b = select(is.yw, leans.yw, select(is.xz, leans.xz, own));
    const float2 bends = select(is.xz && is.yw, abs(a - b), abs(a - own));
    return float4(select(a * b <= 0.0, float2(0.0), select(abs(a) < abs(b), a, b)), bends);
}

float erfOf(float x) {  // within a forty-thousandth, and as near nothing as that is
    const float a = abs(x), t = 1.0 / (1.0 + 0.47047 * a), s = a * a;
    const float y = a < 0.5 ? a * (1.1283792 - s * (0.3761264 - s * (0.1128379 - s * 0.0268662))) : 1.0 - t * (0.3480242 + t * (-0.0958798 + t * 0.7478556)) * exp(-s);
    return x < 0.0 ? -y : y;
}
// How much of the light at a place is seen past a thing that is so near at the pixel, 0: nothing stands there, and leans so (haloLean): how near its plane is where
// the light comes from; the less surely, the more its lean changes on the way.
float haloSeen(float4 where, float near, float4 lean = float4(0.0)) {
    if (!(near > 0.0)) return 1.0;
    const float there = near * clamp(1.0 + dot(lean.xy, where.zw), 0.5, 2.0), loose = 2.0 * near * dot(lean.zw, abs(where.zw));
    return 0.5 + 0.5 * erfOf((where.x - there) / (1.4142136 * max(sqrt(where.y * where.y + loose * loose), 1e-12)));
}
