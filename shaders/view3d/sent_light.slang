// The light from all round at a step, and what the scene's surfaces send back of its lights in it, as the build measured that at some
// places in the world: at any point the places' mean, each counted by how near it is. What reads it takes it from a grid that
// engine.sent_grid (sent_grid.slang) fills once for as long as the places and their light are the same, so that what a point costs does
// not hang on how many places there are.
#pragma once
struct AroundLight {
    float4 overhead, horizon, ground, fill;  // overhead.w: how many places there are; fill.w: how far off things take from the fill
    // The grid's knots, finer about the middle of the places: knot (asinh((x - middle) finer) - first) knots, along x, y and z.
    float4 middle, finer, first, knots;      // middle.w: what 1 in the grid stands for, pre-exposed; finer.w: 1 where a second grid lies under it
};
// What arrives at a point on a surface that faces `way`: for a colour x + dot(yzw, way); and what of it a hollow lacks.
struct SentSums {
    float4 red, green, blue;
    float3 lacks;
};
// kSentKnots knots an axis in one picture: a tile for each in z, and that four times, a corner each for red, green, blue and what a
// hollow lacks. More numbers of a knot would be another such picture. (sent_grid.h) Where some of the light comes straight of glows whose light
// engine.glow_light finds, the same without that lies under it, for the surfaces that have it from there (scene::SentAround's `straight`).
static const uint kSentKnots = 64u, kSentAcross = 8u, kSentTile = kSentKnots * kSentAcross, kSentSide = 2u * kSentTile;
struct SentGrid {
    DescriptorHandle<Texture2D<float4>> sums;
    DescriptorHandle<SamplerState> linear;  // stops at the edge
};
// Between the eight knots about the point. Beyond the grid it is as at its edge, which lies where no place counts for much any more.
SentSums sentIn(SentGrid grid, AroundLight* c, float3 at, bool glowsApart = false) {
    const float3 x = (at - c->middle.xyz) * c->finer.xyz, y = sign(x) * log(abs(x) + sqrt(x * x + 1.0));
    const float3 u = clamp((y - c->first.xyz) * c->knots.xyz, 0.0, float(kSentKnots - 1u));
    const float low = min(floor(u.z), float(kSentKnots - 2u)), f = u.z - low, high = low + 1.0;
    const float2 xy = u.xy + 0.5;
    const float2 a = xy + float(kSentKnots) * float2(fmod(low, float(kSentAcross)), floor(low / float(kSentAcross)));
    const float2 b = xy + float(kSentKnots) * float2(fmod(high, float(kSentAcross)), floor(high / float(kSentAcross)));
    const float below = glowsApart ? c->finer.w * float(kSentSide) : 0.0;
    const float2 over = 1.0 / float2(float(kSentSide), (1.0 + c->finer.w) * float(kSentSide));
    float4 v[4];
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        const float2 to = float(kSentTile) * float2(float(k & 1u), float(k >> 1)) + float2(0.0, below);
        v[k] = lerp(grid.sums.SampleLevel(grid.linear, (a + to) * over, 0.0), grid.sums.SampleLevel(grid.linear, (b + to) * over, 0.0), f) * c->middle.w;
    }
    SentSums o;
    o.red = v[0], o.green = v[1], o.blue = v[2], o.lacks = v[3].xyz;
    return o;
}
