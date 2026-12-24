// How much of a light that is equal on all sides a surface mirrors, and what the bounces after the first add: for every
// path that shades one (tier1_geometry.slang, light/lamps.slang), so that they give the same bits: every product that goes
// into a sum is a `mad`, and the rest is `precise`, since a compiler that may fuse or reorder does so by what else a kernel
// computes. No texture, no binding.
//
// Include as "palladion/mirrored.slang". A guard and not #pragma once: view3d's kernels meet it under two paths.
#ifndef PALLADION_MIRRORED
#define PALLADION_MIRRORED

// The cosine of the view with the normal, both unit, kept off zero.
[ForceInline]
float viewCosine(float3 n, float3 v) {
    precise float c = dot(n, v);
    return max(c, 1e-4);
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
    precise float4 byWidth = float4(1.0, width, width * width, width * width * width), byRoughness = float4(1.0, r, width, width * r);
    precise float p4 = dot(P[4], byWidth), p3 = dot(P[3], byWidth), p2 = dot(P[2], byWidth), p1 = dot(P[1], byWidth), p0 = dot(P[0], byWidth);
    precise float q3 = dot(Q[3], byRoughness), q2 = dot(Q[2], byRoughness), q1 = dot(Q[1], byRoughness), q0 = dot(Q[0], byRoughness);
    const float p = mad(z, mad(z, mad(z, mad(z, p4, p3), p2), p1), p0), q = mad(u, mad(u, mad(u, q3, q2), q1), q0);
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

// The first bounce's light with that of the others. Neither this nor the matte parts are fused with the sum they go into: a
// compiler that may fuse one of the two takes another in another kernel, and in a loop over lamps than without one.
[ForceInline]
float3 withBounces(float3 once, float3 bounces) {
    precise float3 all = once * bounces;
    return all;
}

#endif
