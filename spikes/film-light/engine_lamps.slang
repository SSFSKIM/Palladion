// The engine's closed forms for lamps (shaders/light/lamps.slang and shaders/common/palladion/mirrored.slang on c5/surface-light, 46c07b9002), to be included inside a namespace.
// How much of a light that is equal on all sides a surface mirrors, and what the bounces after the first add: for every
// path that shades one (tier1_geometry.slang, light/lamps.slang), so that they give the same bits: every product that goes
// into a sum is a `mad`, and the rest is `precise`, since a compiler that may fuse or reorder does so by what else a kernel
// computes. A `dot` is such a sum too. No texture, no binding.
//
// Include as "palladion/mirrored.slang". A guard and not #pragma once: view3d's kernels meet it under two paths.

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
float3 mirroredOpen(float3 f0, float width, float3 v, float4 a, float4 b) {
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
    return saturate((f0 * (whole - edge) + edge) / max(mirroredOnce(m, f0), 1e-4));
}

// How a surface answers light: what a material returns (Scattering), and what one lamp, the sky or an even light gives
// a surface that is described so (lampLight and the functions under it). For any kernel or fragment shader: nothing here
// takes a derivative, reads shared memory or names a binding.
//
// The rules of use
// - A caller loops over its lamps and multiplies each by how much of it arrives; nothing here knows of shadow or
//   occlusion. LampLight keeps the diffuse and the mirrored part apart, for what darkens them differently.
// - Everything about the surface alone is found once: Scattering, then its Lobe. That reads nothing where no rectangle
//   and no sky is lit, else a table (four reads of 16 bytes); lamps read nothing.
// - The mirrored part of every lamp holds the bounces after the first (Lobe::bounces): a caller adds none.
// - All light is pre-exposed: a Lamp's `light` is multiplied by the camera's exposure where it is written
//   (cpp/render/light, lamps.h, which writes these records from lumens, lux and metres).
//
// The model is the renderer's: GGX with height-correlated Smith visibility, Schlick's Fresnel with the half vector, what
// bounces more than once, and Lambert times 1 - F. A Directional lamp gives the bits of tier1_geometry.slang's addLight,
// an Even one those of its constant environment.

static const float kLampPi = 3.14159265358979;

// ---- the surface ---------------------------------------------------------------------------------------------------

// What a pixel covers of the surface: how its position and its unit normal change from this pixel to the next.
struct Footprint {
    float3 positionX, positionY;
    float3 normalX, normalY;
};

// A surface point's scattering and emission: what a material returns, and all that a lamp needs of it.
struct Scattering {
    float3 position;  // in the space the lamps are in
    float3 normal;    // unit, on the viewer's side
    float3 toEye;     // unit
    float nv;         // of the two, at least 1e-4
    float3 diffuse;   // the colour scattered evenly, before what the first bounce mirrors
    float3 f0;        // the share mirrored at normal incidence
    float width;      // GGX's alpha, at least 0.002
    float3 emitted;   // radiance, pre-exposed
};

// The metal and roughness material of today's surfaces.
[ForceInline]
Scattering metalRough(float3 base, float metal, float roughness, float3 emitted, float3 position, float3 normal, float3 toEye) {
    Scattering s;
    s.position = position;
    s.normal = normal;
    s.toEye = toEye;
    s.nv = viewCosine(normal, toEye);
    s.diffuse = base * (1.0 - metal);
    s.f0 = mirroredStraight(base, metal);
    s.width = max(roughness * roughness, 0.002);
    s.emitted = emitted;
    return s;
}

// The width of the highlight once the normals inside the pixel are averaged into it (Tokuyoshi and Kaplanyan, "Improved
// Geometric Specular Antialiasing", 2019): a bent, polished surface then holds still instead of sparkling. All shares add
// to the square of the width.
//   apart: how far the normals within the pixel lie apart: normalsApart of a footprint, and what a normal image's smaller
//          copy has averaged. One limit for both, since a pixel's normals are the same ones however they are told.
//   spread: what the author states of a bent normal (package shaders, withNormal), which has no limit but the widest.
// What has neither keeps its width, bit for bit; so does what is no number.
static const float kMostApart = 0.18;
[ForceInline]
float normalsApart(Footprint f) { return 0.31830989 * (dot(f.normalX, f.normalX) + dot(f.normalY, f.normalY)); }
[ForceInline]
float widthInPixel(float width, float apart, float spread) {
    const float more = (apart > 0.0 ? min(apart, kMostApart) : 0.0) + (spread > 0.0 ? spread : 0.0);
    return more > 0.0 ? sqrt(min(width * width + more, 1.0)) : width;
}
[ForceInline]
float widthInPixel(float width, Footprint f) { return widthInPixel(width, normalsApart(f), 0.0); }

// A bent normal as a surface may be shaded with: one that looks away from the viewer is turned back to where it is seen
// just along the surface. All unit. Whether a lamp stands behind the surface is asked of the flat normal alone.
[ForceInline]
float3 towardsViewer(float3 bent, float3 toEye) {
    const float c = dot(bent, toEye), least = 0.01;
    if (c >= least) return bent;
    const float3 along = bent - toEye * c;
    const float size2 = dot(along, along);
    // Straight away from the viewer there is no nearest one: towards the viewer then.
    return size2 > 1e-10 ? along * (sqrt(1.0 - least * least) * rsqrt(size2)) + toEye * least : toEye;
}

// ---- a lamp --------------------------------------------------------------------------------------------------------

static const uint kLampDirectional = 0u;  // a sun without a width
static const uint kLampSun = 1u;          // with one
static const uint kLampRectangle = 2u;
static const uint kLampSky = 3u;
static const uint kLampEven = 4u;    // the constant environment, and the fill: equal on all sides
static const uint kLampSphere = 5u;  // no scene states one yet; it is the sun's function at another direction per point

static const uint kLampTwoSided = 1u;

// One lamp, 64 bytes; lamps.h's LampRecord. A sky's height above the horizon is along +Z.
struct Lamp {
    float3 at;     // Directional, Sun: unit, towards the lamp. Rectangle, Sphere: its middle
    uint kind;
    float3 x;      // Rectangle: from the middle to the edge along its local X. Sky: the colour at the horizon
    float size;    // Sun: the disc's radius as a chord of the unit sphere, 2 sin(angle / 4). Sphere: its radius
    float3 y;      // Rectangle: the same along local Y. Sky: the colour below the horizon
    uint flags;
    float3 light;  // Directional, Sun: illuminance. Rectangle: luminance. Sky: the colour overhead. Even: its radiance.
                   // Sphere: illuminance at one metre
    float unused;
};

// What one lamp gives, unblocked: (diffuse + mirrored) * light * cosine.
struct LampLight {
    float3 diffuse;
    float3 mirrored;
    float3 light;
    float cosine;

    [ForceInline] float3 total() { return bothParts(diffuse, mirrored) * light * cosine; }
    [ForceInline] float3 diffusePart() { return diffuse * light * cosine; }
    [ForceInline] float3 mirroredPart() { return mirrored * light * cosine; }
};
[ForceInline]
LampLight noLight() {
    LampLight o;
    o.diffuse = o.mirrored = o.light = float3(0.0);
    o.cosine = 0.0;
    return o;
}

// ---- what a surface mirrors and what it scatters, of any light -----------------------------------------------------

// How much, for every surface: a closed form (mirrored.slang), so that it is the same with and without a table. The lobe's
// shape, for a rectangle or a sky alone (shapeLobe): a linearly transformed cosine. Directions l are spread as the clamped
// cosine lobe of (row0 . l, row1 . l, row2 . l), and its light is `reflected` * `bounces` of what comes in along it.
struct Lobe {
    float3 reflected;  // by the first bounce
    float3 bounces;    // what the ones after it multiply that by, for any light
    float3 matte;      // what the matte part sends back of any light: its colour times what the first bounce leaves
    float3 row0, row1, row2;
    float mean;   // the length of the mean direction: 1 narrow, 2/3 widest
    float below;  // the share of the fitted lobe that lies under the surface, where GGX sends nothing: up to a hundredth
};
// Without a shape, which a surface under a rectangle or a sky needs too.
[ForceInline]
Lobe lobeOf(Scattering s) {
    const MirrorShares shares = mirrorShares(s.nv, s.width);
    Lobe o = {};
    o.reflected = mirroredOnce(shares, s.f0);
    o.bounces = manyBounces(shares, s.f0);
    o.matte = matteShare(s.diffuse, o.reflected);
    return o;
}

// ---- directions: the sun, today's lamp, a sphere -------------------------------------------------------------------

[ForceInline]
float ggxHeight(float nh, float a) {
    float a2 = a * a;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (kLampPi * d * d);
}
// Height-correlated Smith visibility, 1 / (4 nl nv) folded in.
[ForceInline]
float ggxVisible(float nv, float nl, float a) {
    float a2 = a * a;
    float gv = nl * sqrt(nv * nv * (1.0 - a2) + a2);
    float gl = nv * sqrt(nl * nl * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-7);
}

// Light from one direction. The operations and their order are addLight's (tier1_geometry.slang). Without a branch: a
// compiler that may contract joins a product and the sum it goes into only where no branch lies between them, and
// addLight's sum has none.
[ForceInline]
LampLight directionLight(Scattering s, Lobe lobe, float3 l, float3 illuminance) {
    float nl = dot(s.normal, l);
    bool behind = nl <= 0.0;
    l = select(behind, s.normal, l);  // any direction in front: finite, and its cosine is taken as zero
    float3 h = normalize(s.toEye + l);
    float nh = saturate(dot(s.normal, h));
    float vh = saturate(dot(s.toEye, h));
    float3 F = s.f0 + (1.0 - s.f0) * pow(1.0 - vh, 5.0);
    LampLight o;
    o.diffuse = matteOfLamp(lobe.matte);
    o.mirrored = withBounces(F * (ggxHeight(nh, s.width) * ggxVisible(s.nv, nl, s.width)), lobe.bounces);
    o.light = illuminance;
    o.cosine = behind ? 0.0 : nl;
    return o;
}

// GGX over a disc of directions round l: the mean of D V nl over the disc, so that a polished surface shows the disc and
// a rough one the highlight of a point. `vh` is that of the half vector in the middle of the light that comes back.
//
// The half vectors toEye + l of a disc of directions l end on a flat disc. GGX is the cosine lobe with its slopes shrunk
// by `a`, so stretching space by 1 / a along the surface makes of D the plain cosine lobe and of the disc an ellipse,
// and what D holds between the half vectors is the light of that ellipse on a surface. It is found at the root mu of
//   p' (M + mu)^-1 p + away^2 / mu = 1   (M the ellipse's shape, p and away the origin beside and before its plane),
// by three steps, each through the circle that agrees with the ellipse at the last mu; exact for a circle. This keeps a
// low sun's streak its true length: along the plane of view half vectors lie closer than across it.
// V and nl are taken where the light comes from in the middle. The disc's part below the horizon is cut away. For
// the real sun all of it is within 3% of the highlight's middle; a disc far wider loses light at views lower than its
// radius (0.2 wide, seen at 3 degrees: 13%), and never sends back more than it gets.
[ForceInline]
float ggxOverDisc(Scattering s, float3 l, float nl, float chord, out float vh) {
    const float3 n = s.normal;
    float3 v = s.toEye + n * (s.nv - dot(n, s.toEye));
    float3 flat = l - n * nl;
    float level2 = dot(flat, flat);
    float3 g = level2 > 1e-10 ? flat * rsqrt(level2)
                              : normalize(abs(n.x) < 0.7 ? float3(0.0, n.z, -n.y) : float3(-n.z, 0.0, n.x));
    // Below the horizon by more than half of nv: the smaller disc that reaches from there to the same top, counted wider.
    float up = nl, c = chord, wider = 1.0;
    if (nl - chord < -0.5 * s.nv) {
        float top = nl + chord;
        up = 0.5 * top - 0.25 * s.nv;
        c = 0.5 * top + 0.25 * s.nv;
        wider = chord / c;
    }
    float level = sqrt(max(1.0 - up * up, 0.0));
    float c2 = c * c, sine = c * sqrt(1.0 - 0.25 * c2), cosine = 1.0 - 0.5 * c2;

    // The middle and two half axes, stretched.
    float inverse = 1.0 / s.width;
    float3 p = v + (g * level + n * up) * cosine;
    float pn = dot(n, p);
    p = (p - n * pn) * inverse + n * pn;
    float3 a1 = g * (-up * sine * inverse) + n * (level * sine);
    float3 a2 = cross(n, g) * (sine * inverse);
    float3 area = cross(a1, a2);
    float size = sqrt(max(dot(area, area), 1e-30));
    float3 facing = area / size;
    float away = dot(p, facing), away2 = away * away;
    float3 beside = p - facing * away;
    float trace = dot(a1, a1) + dot(a2, a2), square = size * size;
    float3 q = beside * trace - a1 * dot(a1, beside) - a2 * dot(a2, beside);

    float off2 = dot(beside, beside), radius2 = 0.5 * trace, mu = 1.0, scale = 1.0;
    float3 w = 0.0;
    [ForceUnroll] for (int i = 0; i < 4; ++i) {
        float b = radius2 - away2 - off2;
        float root = sqrt(b * b + 4.0 * radius2 * away2);
        mu = max(b < 0.0 ? 0.5 * (root - b) : 2.0 * radius2 * away2 / max(b + root, 1e-30), 1e-20);
        scale = 1.0 / (mu * mu + mu * trace + square);
        w = (q + beside * mu) * scale;
        if (i < 3) {
            float value = dot(beside, w), k = value / max(dot(w, w), 1e-30);
            off2 = value * k;
            radius2 = max(k - mu, 0.0);
        }
    }
    w += facing * (away / mu);
    float wn = dot(n, w);
    float share = size * abs(away * wn) * sqrt(scale) / (mu * max(dot(w, w), 1e-30));

    // Back from the stretched space: the half vector in the middle of that light, and the direction it mirrors.
    float3 h = normalize(((w - n * wn) * s.width + n * wn) * (wn < 0.0 ? -1.0 : 1.0));
    float nh = max(dot(n, h), 1e-6);
    vh = saturate(dot(v, h));
    float from = 2.0 * vh * nh - s.nv;
    // That direction near the horizon stands for a spread of them, of which only those above count.
    float spread = c * sqrt(mu / (mu + radius2));
    if (from < spread) {
        float above = max(from + spread, 0.0);
        from = above * above / (4.0 * spread);
    }
    // No more than all of the light.
    float back = share * wider * 4.0 * vh * from * ggxVisible(s.nv, from, s.width) / nh;
    return min(back, 1.0) / (kLampPi * chord * chord);
}

// Light from a disc of directions round l: a sun, a sphere lamp. `chord` is the disc's radius, `illuminance` what a
// surface facing it gets. It sets through the horizon over the disc's width.
[ForceInline]
LampLight discLight(Scattering s, Lobe lobe, float3 l, float chord, float3 illuminance) {
    chord = max(chord, 1e-4);  // a point is a disc too small to tell from one
    float up = dot(s.normal, l);
    if (up <= -chord) return noLight();
    float above = up + chord;
    float nl = up < chord ? above * above / (4.0 * chord) : up;
    float vh;
    float mirrored = ggxOverDisc(s, l, up, chord, vh);
    float g = 1.0 - vh, g2 = g * g;
    float3 F = s.f0 + (1.0 - s.f0) * (g2 * g2 * g);
    LampLight o;
    o.diffuse = matteOfLamp(lobe.matte) * nl;
    o.mirrored = F * mirrored * lobe.bounces;
    o.light = illuminance;
    o.cosine = 1.0;
    return o;
}

// ---- the lobe's shape ------------------------------------------------------------------------------------------------

// The table fit_lobes.py writes, kLobeCells x kLobeCells of 16 bytes, wherever the includer keeps it.
interface ILobeTable {
    uint4 cell(uint index);
};
struct LobeTableAt : ILobeTable {
    uint4* cells;
    uint4 cell(uint index) { return cells[index]; }
};
static const uint kLobeCells = 32u;
static const float kLobeRange = 2.5;

[ForceInline]
float4 lobeCorner(uint4 w, out float4 share) {
    int4 lo = asint(uint4(w.x << 16, w.x, w.y << 16, w.y)) >> 16;
    share = float4(float(w.z & 0xFFFFu), float(w.z >> 16), float(w.w & 0xFFFFu), 0.0);
    return float4(lo);
}

[ForceInline]
void shapeLobe<T : ILobeTable>(inout Lobe o, Scattering s, T table) {
    const float last = float(kLobeCells - 1u);
    float2 at = sqrt(saturate(float2(s.nv, s.width))) * last;
    float2 low = min(floor(at), last - 1.0);
    float2 f = at - low;
    uint first = uint(low.y) * kLobeCells + uint(low.x);
    float4 s00, s10, s01, s11;
    float4 x00 = lobeCorner(table.cell(first), s00);
    float4 x10 = lobeCorner(table.cell(first + 1u), s10);
    float4 x01 = lobeCorner(table.cell(first + kLobeCells), s01);
    float4 x11 = lobeCorner(table.cell(first + kLobeCells + 1u), s11);
    float4 x = lerp(lerp(x00, x10, f.x), lerp(x01, x11, f.x), f.y) * (kLobeRange / 32767.0);
    float mean = lerp(lerp(s00.z, s10.z, f.x), lerp(s01.z, s11.z, f.x), f.y) * (1.0 / 65535.0);

    // t towards the eye along the surface, b across. Seen straight on, the lobe is round and any t will do.
    float nv = min(s.nv, 1.0);
    float3 along = s.toEye - s.normal * dot(s.normal, s.toEye);
    float a2 = dot(along, along);
    float3 t = a2 > 1e-10 ? along * rsqrt(a2)
                          : normalize(abs(s.normal.x) < 0.7 ? float3(0.0, s.normal.z, -s.normal.y) : float3(-s.normal.z, 0.0, s.normal.x));
    float sine = sqrt(1.0 - nv * nv);
    float3 r = s.normal * nv - t * sine;
    float3 q = t * nv + s.normal * sine;
    o.row0 = q * x.x + r * (x.y * sine * s.width);
    o.row1 = cross(s.normal, t);
    o.row2 = (r * x.z + q * (x.w * sine)) * s.width;
    o.mean = mean;
    float2 plane = float2(nv * x.x - sine * sine * x.y * s.width, sine * (nv * x.w - x.z) * s.width);  // row0 . t, row2 . t
    o.below = 0.5 - 0.5 * plane.x * rsqrt(max(dot(plane, plane), 1e-30));
}
[ForceInline]
Lobe lobeOf<T : ILobeTable>(Scattering s, T table) {
    Lobe o = lobeOf(s);
    shapeLobe(o, s, table);
    return o;
}

// ---- the rectangle -------------------------------------------------------------------------------------------------

// The angle between two vectors, 0 to pi, from the length of their cross product and their dot product: to 5e-6 of itself.
[ForceInline]
float4 angleOf(float4 crossed, float4 dotted) {
    float4 c = abs(dotted);
    float4 t = min(crossed, c) / max(max(crossed, c), 1e-30);
    float4 t2 = t * t;
    float4 y = t + t * t2 * (-0.333088999 + t2 * (0.196183083 + t2 * (-0.122514978 + t2 * (0.058770209 - 0.013955081 * t2))));
    y = select(crossed > c, 1.57079633 - y, y);
    return select(dotted < 0.0, 3.14159265 - y, y);
}

// The light of an evenly bright parallelogram `c` +- `x` +- `y` seen from the origin, as a vector: along any unit n it is
// the share, 0 to 1, of the cosine-weighted half-sphere round n that the parallelogram fills. Positive on the side that
// cross(x, y) points away from. All of it must be above the horizon of n (Lambert's formula, an edge at a time).
[ForceInline]
float3 parallelogramFlux(float3 c, float3 x, float3 y) {
    float3 xy = cross(x, y), cx = cross(c, x), cy = cross(c, y);
    // Half the cross product of each edge's ends. From the parts, so that a small lamp far away keeps its digits.
    float3 e0 = xy + cx, e1 = xy + cy, e2 = xy - cx, e3 = xy - cy;
    float4 square = max(float4(dot(e0, e0), dot(e1, e1), dot(e2, e2), dot(e3, e3)), 1e-30);
    float xx = dot(x, x), yy = dot(y, y);
    float sum = dot(c, c), px = 2.0 * dot(c, x), py = 2.0 * dot(c, y);
    float4 dots = float4(sum + yy - xx - py, sum + xx - yy + px, sum + yy - xx + py, sum + xx - yy - px);
    float4 one = rsqrt(square);
    float4 weight = angleOf(2.0 * square * one, dots) * one * (0.5 / kLampPi);
    return e0 * weight.x + e1 * weight.y + e2 * weight.z + e3 * weight.w;
}

// The same for one that the horizon of `n` cuts; h holds the heights of c, x and y above it. What lies below is cut away
// exactly: an edge keeps its plane and loses angle, and one more edge runs along the horizon from where the outline goes
// down to where it comes up.
float3 parallelogramFluxCut(float3 c, float3 x, float3 y, float3 h, float3 n) {
    float3 xy = cross(x, y), cx = cross(c, x), cy = cross(c, y);
    const float3 e[4] = { xy + cx, xy + cy, xy - cx, xy - cy };
    const float3 edge[4] = { 2.0 * x, 2.0 * y, -2.0 * x, -2.0 * y };
    const float rise[4] = { 2.0 * h.y, 2.0 * h.z, -2.0 * h.y, -2.0 * h.z };
    float3 from = c - x - y;
    const float first = h.x - h.y - h.z;
    float low = first;
    float3 down = 0.0, up = 0.0, sum = 0.0;
    [ForceUnroll] for (int i = 0; i < 4; ++i) {
        // The last edge ends at the very height the first began with, so that every way down has its way up.
        float high = i == 3 ? first : low + rise[i];
        float t0 = low < 0.0 ? saturate(low / (low - high)) : 0.0;
        float t1 = high < 0.0 ? saturate(low / (low - high)) : 1.0;
        if (low >= 0.0 || high >= 0.0) {
            float3 a = from + edge[i] * t0, b = from + edge[i] * t1;
            if (low < 0.0) up = a;
            if (high < 0.0) down = b;
            float square = max(dot(e[i], e[i]), 1e-30), one = rsqrt(square);
            sum += e[i] * (angleOf(float4(2.0 * (t1 - t0) * square * one), float4(dot(a, b))).x * one);
        }
        from += edge[i];
        low = high;
    }
    float turn = dot(n, cross(down, up));
    sum += n * ((turn < 0.0 ? -1.0 : 1.0) * angleOf(float4(abs(turn)), float4(dot(down, up))).x);
    return sum * (0.5 / kLampPi);
}

[ForceInline]
float3 fluxAbove(float3 c, float3 x, float3 y, float3 h, float3 n) {
    float reach = abs(h.y) + abs(h.z);
    if (h.x >= reach) return parallelogramFlux(c, x, y);
    if (h.x <= -reach) return float3(0.0);
    return parallelogramFluxCut(c, x, y, h, n);
}

// A rectangle of even luminance, one-sided (light leaves it against cross(x, y)) or two-sided.
//   Diffuse: exact.
//   Mirrored: the lobe over the rectangle, exact for the lobe (fit_lobes.py says how near that is to GGX).
[ForceInline]
LampLight rectangleLight(Scattering s, Lobe lobe, float3 middle, float3 x, float3 y, bool twoSided, float3 luminance) {
    float3 c = middle - s.position;
    float side = dot(c, cross(x, y));
    float3 h = float3(dot(s.normal, c), dot(s.normal, x), dot(s.normal, y));
    float reach = abs(h.y) + abs(h.z), top = h.x + reach;
    if ((side <= 0.0 && !twoSided) || top <= 0.0) return noLight();
    if (side < 0.0) { x = -x; h.y = -h.y; }
    LampLight o;
    o.light = luminance;
    o.cosine = 1.0;
    o.diffuse = float3(0.0);
    if (any(s.diffuse > 0.0)) {
        o.diffuse = lobe.matte * max(dot(s.normal, fluxAbove(c, x, y, h, s.normal)), 0.0);
    }
    float3 lc = float3(dot(lobe.row0, c), dot(lobe.row1, c), dot(lobe.row2, c));
    float3 lx = float3(dot(lobe.row0, x), dot(lobe.row1, x), dot(lobe.row2, x));
    float3 ly = float3(dot(lobe.row0, y), dot(lobe.row1, y), dot(lobe.row2, y));
    float3 flux = fluxAbove(lc, lx, ly, float3(lc.z, lx.z, ly.z), float3(0.0, 0.0, 1.0));
    // Of a lamp that has set, the fitted lobe still holds up to lobe.below. That much goes over the last eighth of the
    // lamp, so that nothing ends in a line there; a polished lobe has next to nothing below and keeps its edges.
    o.mirrored = lobe.reflected * lobe.bounces * saturate(flux.z - lobe.below * (1.0 - saturate(4.0 * top / max(reach, 1e-30))));
    return o;
}

// ---- light from all round ------------------------------------------------------------------------------------------

// Equal from every side: today's constant environment, and a fill. A white surface in it is white: metal exactly,
// plastic within 0.005. It needs no shape of the lobe.
[ForceInline]
LampLight evenLight(Scattering s, Lobe lobe, float3 radiance) {
    LampLight o;
    o.diffuse = lobe.matte;
    o.mirrored = withBounces(lobe.reflected, lobe.bounces);
    o.light = radiance;
    o.cosine = 1.0;
    return o;
}

// The sky a ray sees: one colour below the horizon; above it, from the horizon's to the one overhead evenly with the
// sine of the height.
[ForceInline]
float3 skyRadiance(float up, float3 overhead, float3 horizon, float3 below) {
    return up < 0.0 ? below : lerp(horizon, overhead, up);
}

// Two thirds of this is the mean over a cosine lobe of the height above a horizon, nothing where below it, for a lobe
// whose axis stands at the sine `c` above that horizon: (sqrt(1 - c^2) + c acos(-c)) / pi, within 1.2e-4.
[ForceInline]
float heightOverHorizon(float c) {
    float c2 = c * c;
    return max(0.5 * c + 0.318422727 + c2 * (0.154850434 + c2 * (0.03902692 + c2 * (-0.046159983 + c2 * 0.033747063))), 0.0);
}

// The whole sky. Diffuse: exact for the sky above. Mirrored: how much of the lobe lies above the horizon is exact for the
// lobe; the mean height there is close.
[ForceInline]
LampLight skyLight(Scattering s, Lobe lobe, float3 overhead, float3 horizon, float3 below) {
    float n = s.normal.z;
    float3 even = lerp(below, horizon, 0.5 + 0.5 * n) + (overhead - horizon) * (2.0 / 3.0 * heightOverHorizon(n));
    // The horizon's plane carried into the lobe's space (cofactors of the rows: their determinant only scales it).
    float3 g = float3(cross(lobe.row1, lobe.row2).z, cross(lobe.row2, lobe.row0).z, cross(lobe.row0, lobe.row1).z);
    float3 axis = cross(lobe.row0, lobe.row1);  // the lobe's own axis, out of its space
    float c = clamp(g.z * rsqrt(max(dot(g, g), 1e-30)), -1.0, 1.0);
    // Height above less height below is the height of the mean direction; that sets the scale.
    float up = lobe.mean * sqrt(dot(g, g) / max(dot(axis, axis), 1e-30)) * heightOverHorizon(c);
    float3 mirrored = lerp(below, horizon, 0.5 + 0.5 * c) + (overhead - horizon) * up;
    LampLight o;
    o.diffuse = lobe.matte * even;
    o.mirrored = lobe.reflected * lobe.bounces * mirrored;
    o.light = float3(1.0);
    o.cosine = 1.0;
    return o;
}

// ---- any lamp ------------------------------------------------------------------------------------------------------

// A set of kinds, for a kernel built for the lamps a frame has: 1 << kLampSun | 1 << kLampRectangle.
static const uint kLampAll = 0x3Fu;
// Whether a set of kinds needs the lobe's shape. Where it does not, lobeOf without a table will do.
bool lampsNeedShape(uint kinds) { return (kinds & (1u << kLampRectangle | 1u << kLampSky)) != 0u; }

[ForceInline]
bool isLamp<let KINDS : uint>(Lamp lamp, uint kind) {
    const uint bit = 1u << kind;
    return (KINDS & bit) != 0u && (KINDS == bit || lamp.kind == kind);
}

// The light of one lamp. KINDS names the kinds that can come; the others cost nothing. With one kind alone nothing is
// asked of lamp.kind.
[ForceInline]
LampLight lampLight<let KINDS : uint>(Scattering s, Lobe lobe, Lamp lamp) {
    if (isLamp<KINDS>(lamp, kLampDirectional)) return directionLight(s, lobe, lamp.at, lamp.light);
    if (isLamp<KINDS>(lamp, kLampSun)) return discLight(s, lobe, lamp.at, lamp.size, lamp.light);
    if (isLamp<KINDS>(lamp, kLampRectangle))
        return rectangleLight(s, lobe, lamp.at, lamp.x, lamp.y, (lamp.flags & kLampTwoSided) != 0u, lamp.light);
    if (isLamp<KINDS>(lamp, kLampSky)) return skyLight(s, lobe, lamp.light, lamp.x, lamp.y);
    if (isLamp<KINDS>(lamp, kLampEven)) return evenLight(s, lobe, lamp.light);
    if (isLamp<KINDS>(lamp, kLampSphere)) {
        float3 to = lamp.at - s.position;
        float d2 = max(dot(to, to), max(lamp.size * lamp.size * 1.0001, 1e-12)), one = rsqrt(d2);
        float sine2 = lamp.size * lamp.size * one * one;
        return discLight(s, lobe, to * one, sqrt(2.0 * sine2 / (1.0 + sqrt(1.0 - sine2))), lamp.light * (one * one));
    }
    return noLight();
}
