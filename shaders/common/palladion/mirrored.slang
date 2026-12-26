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
// The share mirrored straight on: 0.04 of every colour where there is no metal, the metal's colour where there is. Held to
// its range, or each bounce would add to the light (manyBounces). `specular` is times those 0.04 (package.fbs, Specular).
[ForceInline]
float3 mirroredStraight(float3 base, float metal, float specular = 1.0) {
    precise float rest = min(0.04 * specular, 1.0) * (1.0 - metal);
    return mad(saturate(base), float3(metal), float3(rest));
}

// And the share mirrored at the edge, where all that has a gloss mirrors everything: less of a surface that is no metal and has
// less gloss than others, down to none. 1 exactly where `specular` is.
[ForceInline]
float mirroredEdge(float metal, float specular) {
    precise float less = 1.0 - saturate(specular), edge = 1.0 - less * (1.0 - metal);
    return edge;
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

// What one bounce mirrors of a light of one from all sides: the albedo of the lobe. `f90`: mirroredEdge's.
[ForceInline]
float3 mirroredOnce(MirrorShares m, float3 f0, float f90 = 1.0) {
    precise float apart = m.whole - m.edge, edge = m.edge * f90;
    return mad(f0, float3(apart), float3(edge));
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

// How much of the sky a lobe finds open, for each colour of f0 (mirroredStraight's): what to multiply its light by where
// something stands in the way. `a` and `b` say what is open by direction, as coefficients of eight functions of a direction
// over the surface's upper half sphere, in the frame of `v`, towards the eye, with z the normal. With r = sqrt(2):
//   a: r*.282095; r*.488603 x; r*.488603 y; r*.315392 (3zz-1)
//   b: r*.546274 (xx-yy); r*.546274 (2xy); r*.457046 x (5zz-1); r*.457046 y (5zz-1)
// All open is a.x = 2.506628 and no other. shaders/light/fit_open.py's fit of the lobe's means of those functions, by the
// lobe that `whole` sums and the one that `edge` does: within 0.01 rms, at most 0.07 for a polished surface.
[ForceInline]
float4 openMeans(float4 c[16], float nv, float width) {
    float4 o = 0.0;
    [ForceUnroll] for (int i = 3; i >= 0; --i)
        o = o * nv + (((c[4 * i + 3] * width + c[4 * i + 2]) * width + c[4 * i + 1]) * width + c[4 * i]);
    return o;
}
[ForceInline]
float3 mirroredOpen(float3 f0, float width, float3 v, float4 a, float4 b, float f90 = 1.0) {
    static const float4 WHOLE[16] = {
        float4(-0.696739, -0.445207, 0.775307, 0.618557), float4(1.70872, 2.83833, -2.50062, -4.5184),
        float4(-1.68003, -4.57275, 3.08815, 8.27435), float4(0.674438, 2.22409, -1.37924, -4.44933),
        float4(-0.137211, -0.2515, 0.263112, 0.534694), float4(-3.498, -2.08958, 3.32559, 0.523099),
        float4(9.06358, 9.08499, -10.1857, -5.92934), float4(-5.57317, -6.44167, 6.80508, 5.12988),
        float4(0.355028, 1.90492, -0.670406, -4.51676), float4(4.21438, -2.71046, -3.42689, 14.9371),
        float4(-12.5151, -6.4276, 13.0463, -12.9289), float4(8.21473, 6.8707, -9.30835, 2.16226),
        float4(-0.238003, -0.296531, 0.471724, 0.726178), float4(-1.85376, 0.00131166, 1.26599, -2.15666),
        float4(6.027, 3.64311, -6.15761, 0.378692), float4(-4.08431, -3.15352, 4.62259, 1.22313) };
    static const float4 EDGE[16] = {
        float4(-0.691987, -0.446707, 0.774425, 0.646747), float4(0.306225, 1.0165, -0.648608, -2.35524),
        float4(-0.292867, -1.42647, 0.505231, 3.5412), float4(0.105648, 0.603256, -0.179488, -1.61844),
        float4(-0.0344755, -0.165602, 0.0704217, 0.285907), float4(-0.53701, -0.392498, 0.940633, 0.58746),
        float4(1.36819, 1.87243, -2.48479, -2.73997), float4(-0.68936, -0.93349, 1.1803, 0.943987),
        float4(0.157519, 2.10965, -0.301608, -4.38713), float4(0.356512, -7.89399, 0.00762503, 19.8824),
        float4(-1.2945, 10.4381, -0.192434, -33.1891), float4(0.294805, -6.32374, 1.73624, 21.9348),
        float4(-0.17091, -0.88026, 0.3126, 1.1363), float4(-3.15694, 1.48986, 5.85058, -1.39979),
        float4(5.8471, -0.230461, -10.6013, 2.44169), float4(-2.80099, 0.803413, 4.28095, -5.24408) };
    const float nv = max(v.z, 1e-4);
    const MirrorShares m = mirrorShares(nv, width);
    const float4 turned = float4(a.y * v.x + a.z * v.y, a.w, b.x * (v.x * v.x - v.y * v.y) + b.y * 2.0 * v.x * v.y, b.z * v.x + b.w * v.y);
    const float even = a.x * 0.398942;
    const float whole = m.whole * saturate(even + dot(turned, openMeans(WHOLE, nv, width)));
    const float edge = m.edge * saturate(even + dot(turned, openMeans(EDGE, nv, width)));
    return saturate((f0 * (whole - edge) + edge * f90) / max(mirroredOnce(m, f0, f90), 1e-4));
}

#endif
