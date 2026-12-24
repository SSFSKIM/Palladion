// How much of a light that is equal on all sides a surface mirrors, and what the bounces after the first add: for every
// path that shades one (tier1_geometry.slang, light/lamps.slang), so that they give the same bits: every product that goes
// into a sum is a `mad`, or `precise`, since a compiler that may fuse them does so by what else a kernel computes. No
// texture, no binding.
//
// Include as "palladion/mirrored.slang". A guard and not #pragma once: view3d's kernels meet it under two paths.
#ifndef PALLADION_MIRRORED
#define PALLADION_MIRRORED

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
    const float u = width / (width + nv), z = sqrt(1.0 - u), r = sqrt(width);
    const float4 byWidth = float4(1.0, width, width * width, width * width * width), byRoughness = float4(1.0, r, width, width * r);
    const float p = mad(z, mad(z, mad(z, mad(z, dot(P[4], byWidth), dot(P[3], byWidth)), dot(P[2], byWidth)), dot(P[1], byWidth)), dot(P[0], byWidth));
    const float q = mad(u, mad(u, mad(u, dot(Q[3], byRoughness), dot(Q[2], byRoughness)), dot(Q[1], byRoughness)), dot(Q[0], byRoughness));
    const float g = 1.0 - nv, g2 = g * g;
    MirrorShares o;
    o.whole = mad(-u * (1.0 - u), p, 1.0);
    o.edge = g2 * g2 * g / mad(u, q, 1.0);
    return o;
}

// What one bounce mirrors of a light of one from all sides: the albedo of the lobe.
[ForceInline]
float3 mirroredOnce(MirrorShares m, float3 f0) { return mad(f0, float3(m.whole - m.edge), float3(m.edge)); }

// What to multiply the mirrored part of any light by for what bounces more than once between the slopes of a rough surface:
// one for a polished surface; for a white metal just what makes it send back all that it gets. The first bounce leaves
// 1 - whole to go on, tinted once more at each bounce; of that the share `leaves` gets out each time and the rest goes round
// again: f0 leaves + f0^2 (1 - leaves) leaves + ... sqrt(whole) for it meets rays that bounce until they leave within 0.008
// of the light (rms; light/check_bounces.py). All of it (Turquin's compensation) makes a rough coloured metal up to 0.06 too pale.
[ForceInline]
float3 manyBounces(MirrorShares m, float3 f0) {
    const float leaves = sqrt(m.whole);
    return mad(f0 * ((1.0 / m.whole - 1.0) * leaves), 1.0 / mad(-f0, float3(1.0 - leaves), float3(1.0)), float3(1.0));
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
