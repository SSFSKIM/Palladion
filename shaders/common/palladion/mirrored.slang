// How much of a light that is equal on all sides a surface mirrors, and what the bounces after the first add: for every
// path that shades one (tier1_geometry.slang, light/lamps.slang), so that they give the same bits: every product that goes
// into a sum is a `mad`, and the rest is `precise`, since a compiler that may fuse or reorder does so by what else a kernel
// computes. A `dot` is such a sum too. No texture, no binding.
//
// Include as "palladion/mirrored.slang". A guard and not #pragma once: view3d's kernels meet it under two paths.
#ifndef PALLADION_MIRRORED
#define PALLADION_MIRRORED

// The cosine of the view with the normal, both unit, kept off zero.
[ForceInline]
float viewCosine(float3 n, float3 v) {
    precise float x = n.x * v.x;
    return max(mad(n.z, v.z, mad(n.y, v.y, x)), 1e-4);
}
// The share mirrored straight on: 0.04 of every colour where there is no metal, the metal's colour where there is.
[ForceInline]
float3 mirroredStraight(float3 base, float metal) {
    precise float rest = 0.04 * (1.0 - metal);
    return mad(base, float3(metal), float3(rest));
}

// Of GGX with height-correlated Smith visibility, summed over all directions the light comes from.
struct MirrorShares {
    float whole;  // what one bounce mirrors of it in all, for f0 = 1: as little as 0.31 of a rough surface seen straight on
    float edge;   // the same by Schlick's weight (1 - v.h)^5
};

[ForceInline]
float cubic(float4 c, float x) { return mad(mad(mad(c.w, x, c.z), x, c.y), x, c.x); }

// shaders/light/fit_shares.py's fit: `whole` within 0.5% of itself, `edge` within 0.004 where nv is over 0.002 and
// within 0.013 nearer to the edge. A polished surface has 1 and (1 - nv)^5. `width` is GGX's alpha, over 0.
[ForceInline]
MirrorShares mirrorShares(float nv, float width) {
    static const float4 P[5] = {
        float4(0.9367723, -1.259711, -3.156413, 11.20348),    float4(-4.567853, 7.5641, 75.82396, -114.7387),
        float4(8.505906, -13.4718, -262.7654, 366.0501),      float4(-2.470804, 5.52505, 356.3264, -487.5255),
        float4(-2.562377, 1.634667, -161.4613, 228.7836) };
    static const float4 Q[4] = {
        float4(-0.1918888, 0.08707099, 28.45853, -130.5663),  float4(3.170665, -5.965793, 21.36423, 367.1284),
        float4(-6.348626, 23.62482, -144.5402, -245.0585),    float4(3.361904, -16.37827, 101.8299, 22.0932) };
    precise float u = width / (width + nv), down = 1.0 - u, z = sqrt(down), r = sqrt(width);
    const float p = mad(z, mad(z, mad(z, mad(z, cubic(P[4], width), cubic(P[3], width)), cubic(P[2], width)), cubic(P[1], width)), cubic(P[0], width));
    const float q = mad(u, mad(u, mad(u, cubic(Q[3], r), cubic(Q[2], r)), cubic(Q[1], r)), cubic(Q[0], r));
    precise float g = 1.0 - nv, g2 = g * g, scaled = -u * down, polished = g2 * g2 * g, edge = polished / mad(u, q, 1.0);
    MirrorShares o;
    o.whole = mad(scaled, p, 1.0);
    o.edge = edge;
    return o;
}

// What one bounce mirrors of a light of one from all sides: the albedo of the lobe.
[ForceInline]
float3 mirroredOnce(MirrorShares m, float3 f0) {
    precise float apart = m.whole - m.edge;
    return mad(f0, float3(apart), float3(m.edge));
}

// What to multiply the mirrored part of any light by for what bounces more than once between the slopes of a rough surface:
// one for a polished surface; for a white metal just what makes it send back all that it gets. The first bounce leaves
// 1 - whole to go on, tinted once more at each bounce; of that the share `leaves` gets out each time and the rest goes round
// again: f0 leaves + f0^2 (1 - leaves) leaves + ... sqrt(whole) for it meets rays that bounce until they leave within 0.008
// of the light (rms; light/check_bounces.py). All of it (Turquin's compensation) makes a rough coloured metal up to 0.06 too pale.
[ForceInline]
float3 manyBounces(MirrorShares m, float3 f0) {
    precise float leaves = sqrt(m.whole), stays = 1.0 - leaves, more = (1.0 / m.whole - 1.0) * leaves;
    precise float3 second = f0 * more, again = 1.0 / mad(-f0, float3(stays), float3(1.0));
    return mad(second, again, float3(1.0));
}

// The matte part, of any light: `diffuse` gets what the first bounce leaves of a light from all sides, whichever side a lamp
// stands on, so that a white surface is white in even light and lamps that add up to it. Asked once a surface.
[ForceInline]
float3 matteShare(float3 diffuse, float3 once) {
    precise float3 left = diffuse * (1.0 - once);
    return left;
}

// The matte part of a lamp's light, by its cosine.
[ForceInline]
float3 matteOfLamp(float3 matte) {
    precise float3 one = matte * 0.318309886;
    return one;
}

// The first bounce's light with that of the others.
[ForceInline]
float3 withBounces(float3 once, float3 bounces) {
    precise float3 all = once * bounces;
    return all;
}

// The two parts of a light. Both are products, and a compiler that may fuse one into the sum takes another in another kernel,
// or in a loop over lamps than without one, even where the products are `precise`: the sum has to be.
[ForceInline]
float3 bothParts(float3 matte, float3 mirrored) {
    precise float3 sum = matte + mirrored;
    return sum;
}

#endif
