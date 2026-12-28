// What lies over a surface's own gloss and matte part (package.fbs, Coat and Sheen): a clear coat, a thin layer of index 1.5
// with a gloss and a normal of its own, and over that a sheen, fibres that stand off the surface. Each sends back its share of
// what falls on it, by the eye's side, and the rest goes on to what lies under it and back, as the 3D light page has it
// (docs/doperpowers/specs/2026-12-24-3d-light-definition.md).
//
// Under a lamp the coat is one more GGX lobe by lamps.slang's own functions, and the sheen a cosine lobe moved by a matrix
// (Zeltner, Burley and Chiang, "Practical Multiple-Scattering Sheen Using Linearly Transformed Cosines", 2022, by the forms
// that MaterialX fitted to its table), which a panel and a ball are laid over exactly, as they are over a matte surface.
#pragma once
#define LAMPS_LAYERS  // before anything has lamps.slang
#include "lamps.slang"

// Of a surface at a place, with its images. All 0 but the normal: none.
struct Layers {
    float coat, coatRoughness;  // 0 to 1
    float3 coatNormal;          // unit
    float3 sheen;               // as light, 0 to 1
    float sheenRoughness;       // 0.01 to 1
    float anisotropy;           // 0 to 1
    float3 along;               // the way in which its gloss is drawn out: unit, in the surface as it is shaded
    float apart;                // how far the pixel's normals lie apart (widthInPixel)
    float turns;                // of that way over the pixel: the mean of the square of its angle's sine, to a half
    [ForceInline] bool any() { return coat > 0.0 || sheen.x > 0.0 || sheen.y > 0.0 || sheen.z > 0.0; }
};

// ---- a gloss drawn out one way ---------------------------------------------------------------------------------------

[ForceInline]
Scattering drawnOut(Scattering s, Layers y) {
    if (y.anisotropy > 0.0) {
        // Where the way turns within a pixel, as about a pole or a lathe's middle, each width gets of the other's.
        const float wide = s.width + (1.0 - s.width) * y.anisotropy * y.anisotropy, wide2 = wide * wide, narrow2 = s.width * s.width;
        s.widthAlong = sqrt(lerp(wide2, narrow2, y.turns)), s.width = sqrt(lerp(narrow2, wide2, y.turns)), s.along = y.along;
    }
    return s;
}
// The table fit_drawn_lobes.py writes, whose docstring says what the numbers are.
struct DrawnCell { uint w[5]; };
static const uint4 kDrawnCells = uint4(12, 7, 9, 7);
static const float kDrawnRange = 4.0;
static const uint kDrawnTableBytes = 12u * 7u * 9u * 7u * 20u;
// `s` with a widthAlong.
Lobe drawnLobe(Scattering s, DrawnCell* table) {
    // t towards the eye along the surface, b across, as shapeLobe has them.
    const float nv = min(s.nv, 0.9995), sine = sqrt(1.0 - nv * nv);
    float3 t = s.toEye - s.normal * dot(s.normal, s.toEye);
    const float t2 = dot(t, t);
    t = t2 > 1e-10 ? t * rsqrt(t2) : s.along;
    const float3 b = cross(s.normal, t);
    const float c = dot(s.along, t), d = dot(s.along, b), turned = c * d < 0.0 ? -1.0 : 1.0;
    const float anisotropy = sqrt(saturate((s.widthAlong - s.width) / max(1.0 - s.width, 1e-6)));

    const float4 at = float4(sqrt(nv), atan2(abs(d), abs(c)) * (2.0 / kLampPi), sqrt(s.width), anisotropy) * (float4(kDrawnCells) - 1.0);
    const float4 low = clamp(floor(at), 0.0, float4(kDrawnCells) - 2.0), f = saturate(at - low);
    const uint4 first = uint4(low);
    float x[10];
    [ForceUnroll] for (uint k = 0u; k < 10u; ++k) x[k] = 0.0;
    for (uint corner = 0u; corner < 16u; ++corner) {
        const uint4 up = uint4(corner, corner >> 1, corner >> 2, corner >> 3) & 1u, on = first + up;
        const float4 near = select(up != 0u, f, 1.0 - f);
        const float share = near.x * near.y * near.z * near.w;
        const DrawnCell cell = table[on.x + kDrawnCells.x * (on.y + kDrawnCells.y * (on.z + kDrawnCells.z * on.w))];
        [ForceUnroll] for (uint k = 0u; k < 10u; ++k) {
            const uint half = cell.w[k >> 1] >> 16 * (k & 1u);
            x[k] += share * (k < 7u ? float(int(half << 16) >> 16) * (kDrawnRange / 32767.0) : float(half & 0xffffu) * (1.0 / 65535.0));
        }
    }

    MirrorShares shares;
    shares.whole = x[8], shares.edge = x[9];
    Lobe o = (Lobe)0;
    o.reflected = mirroredOnce(shares, s.f0, s.f90), o.whole = shares.whole;
    o.bounces = manyBounces(shares, s.f0);
    o.matte = matteShare(s.diffuse, o.reflected);
    // The lobe's middle, the two ways the half vector leans into, as the reflection turns them there, and the lobe's half
    // axes; the rows are the axes' inverse, but for its size.
    const float3 r = s.normal * nv - t * sine, q = t * nv + s.normal * sine;
    const float far = x[0] * x[0] + x[1] * x[1];
    const float3 middle = (q * (2.0 * x[0]) + b * (2.0 * turned * x[1]) + r * (1.0 - far)) * (1.0 / (1.0 + far));
    const float3 v = t * sine + s.normal * nv, h = normalize(v + middle), across = cross(s.normal, s.along);
    const float3 p1 = s.along - h * dot(h, s.along), p2 = across - h * dot(h, across);
    const float3 e1 = 2.0 * (dot(v, p1) * h + dot(v, h) * p1), e2 = 2.0 * (dot(v, p2) * h + dot(v, h) * p2);
    const float3 half1 = e1 * (1.0 + x[2]) + e2 * (turned * x[3]) + middle * (c < 0.0 ? -x[4] : x[4]);
    const float3 half2 = e2 * (s.width + x[5] * s.widthAlong * s.widthAlong) + middle * ((d < 0.0 ? -x[6] : x[6]) * s.widthAlong);
    o.row0 = cross(half2, middle);
    o.row1 = cross(middle, half1) * s.widthAlong;
    o.row2 = cross(half1, half2) * s.widthAlong;
    o.mean = x[7];
    const float3 down = float3(dot(cross(o.row1, o.row2), s.normal), dot(cross(o.row2, o.row0), s.normal), dot(cross(o.row0, o.row1), s.normal));
    o.below = 0.5 - 0.5 * down.z * rsqrt(max(dot(down, down), 1e-30));
    return o;
}

// The same as a lamp needs it.
struct Over {
    Scattering coat;
    Lobe coatLobe;
    float coated;   // how much of a coat there is
    Lobe fibres;    // of the sheen; `reflected`: what it sends back
    float under;    // what is left for what lies under both, and for the light that that gives off itself
    float between;  // and for the coat
};

// ---- the sheen -----------------------------------------------------------------------------------------------------

// What the fibres send back of a light from one side, at the cosine `x` of the eye's way and the roughness `r`.
[ForceInline]
float sheenBack(float x, float r) {
    const float s = r * (0.0206607 + 1.58491 * r) / (0.0379424 + r * (1.32227 + r));
    const float m = r * (-0.193854 + r * (-1.14885 + r * (1.7932 - 0.95943 * r * r))) / (0.046391 + r);
    const float o = r * (0.000654023 + r * (-0.0207818 + 0.119681 * r)) / (1.26264 + r * (-1.92021 + r));
    const float at = (x - m) / s;
    return saturate(exp(-0.5 * at * at) * 0.39894228 / s + o);
}
// The length of its mean direction, for a matrix (a, 0, b; 0, a, 0; 0, 0, 1): exact where b is 0, and within 0.012 elsewhere.
[ForceInline]
float sheenMean(float a, float b) {
    const float k = max(1.0 - a * a, 1e-3), root = sqrt(k);
    const float even = min((a * atan(root / a) / root - a * a) / k, 1.0), t = abs(b) / a;
    return even * (1.0 + t * t * (0.05944 + 0.33860 * a) + t * (0.03946 - 0.10543 * a));
}
// Their lobe: the cosine lobe of (row0 . l, row1 . l, row2 . l), whose integral over the half sphere is 1, so nothing of it
// lies below. `mean` is within 0.01 of the length of its mean direction.
[ForceInline]
Lobe sheenLobe(Scattering s, float3 back, float r) {
    const float x = saturate(s.nv);
    const float a = r * (2.58126 * x + 0.813703 * r) / (1.0 + 0.310327 * x * x + 2.60994 * x * r);
    const float b = sqrt(1.0 - x) * (r - 1.0) * r * r * r / (0.0000254053 + 1.71228 * x - 1.71506 * x * r + 1.34174 * r * r);
    float3 along = s.toEye - s.normal * dot(s.normal, s.toEye);
    const float a2 = dot(along, along);
    along = a2 > 1e-10 ? along * rsqrt(a2) : normalize(abs(s.normal.x) < 0.7 ? float3(0.0, s.normal.z, -s.normal.y) : float3(-s.normal.z, 0.0, s.normal.x));
    Lobe o = (Lobe)0;
    o.reflected = back;
    o.bounces = 1.0;
    o.row0 = along * a + s.normal * b;
    o.row1 = cross(s.normal, along) * a;
    o.row2 = s.normal;
    o.mean = sheenMean(a, b);
    return o;
}

// What of a light from one side the fibres send to the eye, its cosine in it. `up`: the height of the light over the surface.
[ForceInline]
float sheenAt(Lobe lobe, float3 l, float up) {
    const float3 u = float3(dot(lobe.row0, l), dot(lobe.row1, l), up);
    const float a2 = dot(lobe.row1, lobe.row1), one = 1.0 / max(dot(u, u), 1e-30);
    return max(up, 0.0) * a2 * one * one / kLampPi;
}

// ---- both, at a place ----------------------------------------------------------------------------------------------

// Without the shape of the coat's lobe (shapeLobe). `s` is the surface's own.
[ForceInline]
Over layersOver(Scattering s, Layers y) {
    Over o = (Over)0;
    o.coat = s;
    o.coat.normal = y.coatNormal;
    // Where the coat's own normal looks away from the eye it is seen just over its horizon, in the whole of its lobe.
    const float under = 1e-4 - dot(y.coatNormal, s.toEye);
    if (under > 0.0) o.coat.toEye = normalize(s.toEye + y.coatNormal * under);
    o.coat.nv = viewCosine(y.coatNormal, o.coat.toEye);
    o.coat.diffuse = o.coat.emitted = 0.0, o.coat.widthAlong = 0.0;
    o.coat.f0 = 0.04, o.coat.f90 = 1.0;
    o.coat.width = widthInPixel(max(y.coatRoughness * y.coatRoughness, 0.002), y.apart, 0.0);
    o.coatLobe = lobeOf(o.coat);
    o.coated = y.coat;
    o.between = o.under = 1.0;
    if (any(y.sheen > 0.0)) {
        const float r = y.sheenRoughness, back = sheenBack(saturate(s.nv), r);
        o.fibres = sheenLobe(s, y.sheen * back, r);
        o.between = 1.0 - max(y.sheen.x, max(y.sheen.y, y.sheen.z)) * back;
    }
    o.under = o.between * (1.0 - y.coat * o.coatLobe.reflected.x * o.coatLobe.bounces.x);
    return o;
}

// What the two send of a lamp, all of it arriving: the coat's by itself.
[ForceInline]
float3 layersLight<let KINDS : uint>(Over o, Scattering s, Lamp lamp, PixelOn pixel, out float3 coat) {
    float3 light = 0.0;
    coat = 0.0;
    if (o.coated > 0.0) {
        const LampLight one = lampLight<KINDS>(o.coat, o.coatLobe, lamp, pixel);
        if (one.cosine > 0.0) coat = one.mirroredPart() * (o.coated * o.between);
    }
    if (any(o.fibres.reflected > 0.0)) {
        LampLight one = noLight();
        if (isLamp<KINDS>(lamp, kLampDirectional) || isLamp<KINDS>(lamp, kLampSun)) {
            // A sun's disc sets over its width, and is a point else: next to the lobe even a wide one is narrow.
            const float up = dot(s.normal, lamp.at), chord = isLamp<KINDS>(lamp, kLampSun) ? lamp.size : 0.0, above = max(up + chord, 0.0);
            one.mirrored = o.fibres.reflected * sheenAt(o.fibres, lamp.at, up < chord ? above * above / max(4.0 * chord, 1e-30) : up);
            one.light = lamp.light, one.cosine = 1.0;
        } else if (isLamp<KINDS>(lamp, kLampRectangle)) {
            Scattering bare = s;
            bare.diffuse = 0.0, bare.widthAlong = 0.0;
            one = rectangleLight(bare, o.fibres, lamp.at, lamp.x, lamp.y, (lamp.flags & kLampTwoSided) != 0u, lamp.light);
        } else if (isLamp<KINDS>(lamp, kLampSphere)) {
            BallSeen ball;
            float3 w;
            float fills;
            if (seesBall(s, lamp, pixel, ball)) one.mirrored = o.fibres.reflected * lobeOverBall(o.fibres, ball, 1.0, w, fills), one.light = ball.light, one.cosine = 1.0;
        }
        light += one.mirroredPart() * ((lamp.flags & kLampLessMirrored) != 0u ? lamp.less : 1.0);
    }
    return light;
}
[ForceInline]
float3 layersLight<let KINDS : uint>(Over o, Scattering s, Lamp lamp, PixelOn pixel) {
    float3 coat;
    const float3 fibres = layersLight<KINDS>(o, s, lamp, pixel, coat);
    return fibres + coat;
}
