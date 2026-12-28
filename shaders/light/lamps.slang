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
#pragma once
#include "../common/palladion/mirrored.slang"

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
    float f90;        // and at the edge
    float width;      // GGX's alpha, at least 0.002
    float3 emitted;   // radiance, pre-exposed
#ifdef LAMPS_LAYERS
    float widthAlong;  // over 0: the gloss is drawn out along `along`, unit and in the surface, so wide; `width` is that across it
    float3 along;
#endif
};

// The metal and roughness material of today's surfaces. `specular`: how much white gloss it has, 1 that of glass or of paint.
[ForceInline]
Scattering metalRough(float3 base, float metal, float roughness, float3 emitted, float3 position, float3 normal, float3 toEye, float specular = 1.0) {
    Scattering s;
    s.position = position;
    s.normal = normal;
    s.toEye = toEye;
    s.nv = viewCosine(normal, toEye);
    s.diffuse = base * (1.0 - metal);
    s.f0 = mirroredStraight(base, metal, specular);
    s.f90 = mirroredEdge(metal, specular);
    s.width = max(roughness * roughness, 0.002);
    s.emitted = emitted;
#ifdef LAMPS_LAYERS
    s.widthAlong = 0.0, s.along = 0.0;
#endif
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
static const uint kLampSphere = 5u;

static const uint kLampTwoSided = 1u;  // of a Rectangle
static const uint kLampCone = 2u;      // of a Sphere: it is held to a cone
static const uint kLampWithinFrom = 8u;  // over the flags: one more than the number of the see-through draw that it stands in
static const uint kLampLessMatte = 4u, kLampLessMirrored = 8u;  // one of the two parts gets only the share `less` of its light

// One lamp, 64 bytes; lamps.h's LampRecord. A sky's height above the horizon is along +Z.
struct Lamp {
    float3 at;     // Directional, Sun: unit, towards the lamp. Rectangle, Sphere: its middle
    uint kind;
    float3 x;      // Rectangle: from the middle to the edge along its local X. Sky: the colour at the horizon. Sphere: the way
                   // that a cone goes, unit
    float size;    // Sun: the disc's radius as a chord of the unit sphere, 2 sin(angle / 4). Sphere: its radius
    float3 y;      // Rectangle: the same along local Y. Sky: the colour below the horizon. Sphere: twice what the cosine at a
                   // cone's rim is less than 1, and how much of that the light falls off over
    uint flags;
    float3 light;  // Directional, Sun: illuminance. Rectangle: luminance. Sky: the colour overhead. Even: its radiance.
                   // Sphere: illuminance at one metre
    float less;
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
    float whole;       // the same of a surface that mirrors all: what a light from one way is multiplied by, which has a Fresnel
                       // share of its own (lobeFresnel); 0 of a lobe that has none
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
    o.reflected = mirroredOnce(shares, s.f0, s.f90), o.whole = shares.whole;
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
    float3 F = s.f0 + (s.f90 - s.f0) * pow(1.0 - vh, 5.0);
    LampLight o;
    o.diffuse = matteOfLamp(lobe.matte);
    o.mirrored = withBounces(F * (ggxHeight(nh, s.width) * ggxVisible(s.nv, nl, s.width)), lobe.bounces);
    o.light = illuminance;
    o.cosine = behind ? 0.0 : nl;
    return o;
}

// The light of an ellipse of even brightness, middle `p` and any two half axes that make it, `a1` and `a2`, on what is at the
// origin. As a vector it goes along `w`; along a unit n it is, as a share of the half sphere by the cosine,
// size |away dot(n, w)| sqrt(scale) / (mu dot(w, w)). It is found at the root mu of
//   beside^T (M + mu)^-1 beside + away^2 / mu = 1   (M the ellipse's shape, beside and away the origin before its plane),
// by three steps, each through the circle that agrees with the ellipse at the last mu; exact for a circle.
struct EllipseLight {
    float3 w;
    float size, away, mu, scale, radius2;
};
[ForceInline]
EllipseLight ellipseLight(float3 p, float3 a1, float3 a2) {
    EllipseLight o;
    float3 area = cross(a1, a2);
    o.size = sqrt(max(dot(area, area), 1e-30));
    float3 facing = area / o.size;
    o.away = dot(p, facing);
    float away2 = o.away * o.away;
    float3 beside = p - facing * o.away;
    float trace = dot(a1, a1) + dot(a2, a2), square = o.size * o.size;
    float3 q = beside * trace - a1 * dot(a1, beside) - a2 * dot(a2, beside);

    float off2 = dot(beside, beside);
    o.radius2 = 0.5 * trace, o.mu = 1.0, o.scale = 1.0;
    o.w = 0.0;
    [ForceUnroll] for (int i = 0; i < 4; ++i) {
        float b = o.radius2 - away2 - off2;
        float root = sqrt(b * b + 4.0 * o.radius2 * away2);
        o.mu = max(b < 0.0 ? 0.5 * (root - b) : 2.0 * o.radius2 * away2 / max(b + root, 1e-30), 1e-20);
        o.scale = 1.0 / (o.mu * o.mu + o.mu * trace + square);
        o.w = (q + beside * o.mu) * o.scale;
        if (i < 3) {
            float value = dot(beside, o.w), k = value / max(dot(o.w, o.w), 1e-30);
            off2 = value * k;
            o.radius2 = max(k - o.mu, 0.0);
        }
    }
    o.w += facing * (o.away / o.mu);
    return o;
}

// GGX over a disc of directions round l: the mean of D V nl over the disc, so that a polished surface shows the disc and
// a rough one the highlight of a point. `vh` is that of the half vector in the middle of the light that comes back.
//
// The half vectors toEye + l of a disc of directions l end on a flat disc. GGX is the cosine lobe with its slopes shrunk
// by `a`, so stretching space by 1 / a along the surface makes of D the plain cosine lobe and of the disc an ellipse,
// and what D holds between the half vectors is the light of that ellipse on a surface (ellipseLight). This keeps a low
// sun's streak its true length: along the plane of view half vectors lie closer than across it.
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
    const EllipseLight e = ellipseLight(p, a1, a2);
    const float3 w = e.w;
    const float wn = dot(n, w), share = e.size * abs(e.away * wn) * sqrt(e.scale) / (e.mu * max(dot(w, w), 1e-30));

    // Back from the stretched space: the half vector in the middle of that light, and the direction it mirrors.
    float3 h = normalize(((w - n * wn) * s.width + n * wn) * (wn < 0.0 ? -1.0 : 1.0));
    float nh = max(dot(n, h), 1e-6);
    vh = saturate(dot(v, h));
    float from = 2.0 * vh * nh - s.nv;
    // That direction near the horizon stands for a spread of them, of which only those above count.
    float spread = c * sqrt(e.mu / (e.mu + e.radius2));
    if (from < spread) {
        float above = max(from + spread, 0.0);
        from = above * above / (4.0 * spread);
    }
    // No more than all of the light.
    float back = share * wider * 4.0 * vh * from * ggxVisible(s.nv, from, s.width) / nh;
    return min(back, 1.0) / (kLampPi * chord * chord);
}

#ifdef LAMPS_LAYERS
// The visibility of GGX drawn out, for ways v and l above the surface: ggxVisible with each way's own width.
[ForceInline]
float drawnVisible(Scattering s, float3 v, float nv, float3 l, float nl) {
    const float3 across = cross(s.normal, s.along);
    const float3 gv = float3(dot(v, s.along) * s.widthAlong, dot(v, across) * s.width, nv), gl = float3(dot(l, s.along) * s.widthAlong, dot(l, across) * s.width, nl);
    return 0.5 / max(nl * length(gv) + nv * length(gl), 1e-7);
}
// ggxOverDisc of a gloss that is drawn out: the space is stretched along each of the two ways by its own width. Everything
// else is as there.
float drawnOverDisc(Scattering s, float3 l, float nl, float chord, out float vh) {
    const float3 n = s.normal, across = cross(n, s.along);
    const float3 v = s.toEye + n * (s.nv - dot(n, s.toEye));
    float3 flat = l - n * nl;
    const float level2 = dot(flat, flat);
    const float3 g = level2 > 1e-10 ? flat * rsqrt(level2) : s.along;
    float up = nl, c = chord, wider = 1.0;
    if (nl - chord < -0.5 * s.nv) {
        const float top = nl + chord;
        up = 0.5 * top - 0.25 * s.nv, c = 0.5 * top + 0.25 * s.nv;
        wider = chord / c;
    }
    const float level = sqrt(max(1.0 - up * up, 0.0));
    const float c2 = c * c, sine = c * sqrt(1.0 - 0.25 * c2), cosine = 1.0 - 0.5 * c2;
    const float3 less = float3(1.0 / s.widthAlong, 1.0 / s.width, 1.0);
    const float3 q = v + (g * level + n * up) * cosine, b1 = g * (-up * sine) + n * (level * sine), b2 = cross(n, g) * sine;
    const float3 p = float3(dot(q, s.along), dot(q, across), dot(q, n)) * less, a1 = float3(dot(b1, s.along), dot(b1, across), dot(b1, n)) * less,
                 a2 = float3(dot(b2, s.along), dot(b2, across), dot(b2, n)) * less;
    const EllipseLight e = ellipseLight(p, a1, a2);
    const float3 w = e.w * (e.w.z < 0.0 ? -1.0 : 1.0);
    const float share = e.size * abs(e.away * w.z) * sqrt(e.scale) / (e.mu * max(dot(w, w), 1e-30));
    const float3 h = normalize(s.along * (w.x * s.widthAlong) + across * (w.y * s.width) + n * w.z);
    const float nh = max(dot(n, h), 1e-6);
    vh = saturate(dot(v, h));
    float from = 2.0 * vh * nh - s.nv;
    const float spread = c * sqrt(e.mu / (e.mu + e.radius2));
    if (from < spread) {
        const float above = max(from + spread, 0.0);
        from = above * above / (4.0 * spread);
    }
    const float back = share * wider * 4.0 * vh * from * drawnVisible(s, v, s.nv, h * (2.0 * vh) - v, from) / nh;
    return min(back, 1.0) / (kLampPi * chord * chord);
}
#endif
[ForceInline]
float glossOverDisc(Scattering s, float3 l, float nl, float chord, out float vh) {
#ifdef LAMPS_LAYERS
    if (s.widthAlong > 0.0) return drawnOverDisc(s, l, nl, chord, vh);
#endif
    return ggxOverDisc(s, l, nl, chord, vh);
}

// Light from a disc of directions round l: a sun. `chord` is the disc's radius, `illuminance` what a
// surface facing it gets. It sets through the horizon over the disc's width.
[ForceInline]
LampLight discLight(Scattering s, Lobe lobe, float3 l, float chord, float3 illuminance) {
    chord = max(chord, 1e-4);  // a point is a disc too small to tell from one
    float up = dot(s.normal, l);
    if (up <= -chord) return noLight();
    float above = up + chord;
    float nl = up < chord ? above * above / (4.0 * chord) : up;
    float vh;
    float mirrored = glossOverDisc(s, l, up, chord, vh);
    float g = 1.0 - vh, g2 = g * g;
    float3 F = s.f0 + (s.f90 - s.f0) * (g2 * g2 * g);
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
    [ForceInline] uint4 cell(uint index) { return cells[index]; }  // or Slang breaks off on a Metal module that inlines the rest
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

// The way that `w`, in the space of a lobe, is.
[ForceInline]
float3 wayInLobe(Lobe lobe, float3 w) {
    const float3 a = cross(lobe.row1, lobe.row2), b = cross(lobe.row2, lobe.row0), c = cross(lobe.row0, lobe.row1);
    return (a * w.x + b * w.y + c * w.z) * (dot(lobe.row0, a) < 0.0 ? -1.0 : 1.0);
}

// What the lobe sends back of a light that fills the share `held` of it, about the way that `w` is in the lobe's space: by the
// Fresnel share of that way, which on the far side of a slanting highlight is several times that on the near side, and by the
// mean of all of them for a light that fills the lobe.
[ForceInline]
float3 lobeFresnel(Scattering s, Lobe lobe, float3 w, float held) {
    if (lobe.whole <= 0.0) return lobe.reflected;
    const float3 l = wayInLobe(lobe, w);
    const float vh2 = saturate(0.5 + 0.5 * dot(s.toEye, l) * rsqrt(max(dot(l, l), 1e-30)));
    const float g = 1.0 - sqrt(vh2), g2 = g * g;
    return lerp((s.f0 + (s.f90 - s.f0) * (g2 * g2 * g)) * lobe.whole, lobe.reflected, saturate(held));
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
#ifdef PER_PIXEL  // a view's tile fragments, where a call is a cost (view3d/tile_draw.slang)
PER_PIXEL
#endif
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

#ifdef LAMPS_LAYERS
// GGX that is drawn out, over the rectangle `c` +- `x` +- `y`: the half vectors of what is seen of it, in the space stretched
// along the two ways by their widths, where D is the cosine lobe (as drawnOverDisc). Its edges bend on the way there, so each
// is walked in six; V, the cosine and vh are those of the middle of the light. Within 0.3 % of the streak's top on the mean, and
// 2 % for a rough gloss beside a near panel, where a lobe fitted to it had streaks of its own that aren't there.
struct DrawnOutline {
    float3 along, across, n, v, less;  // the stretched space
    float3 first, last, sum;
    [ForceInline]
    float3 at(float3 p) {
        const float3 half = normalize(p) + v;
        return normalize(float3(dot(half, along), dot(half, across), dot(half, n)) * less);
    }
    // Where a way passes the highlight, as its slopes in units of the widths.
    [ForceInline]
    float2 slope(float3 p) {
        const float3 half = normalize(p) + v;
        return float2(dot(half, along), dot(half, across)) * less.xy / max(dot(half, n), 1e-6);
    }
    [mutating] void stride(float3 to) {
        const float3 here = at(to), crossed = cross(last, here);
        const float sine2 = dot(crossed, crossed), cosine = dot(last, here);
        const float more = cosine > 0.9 ? sine2 * (1.0 / 6.0 + sine2 * (0.075 + sine2 * (0.044642857 + sine2 * 0.030381944)))
                                        : angleOf(float4(sqrt(sine2)), float4(cosine)).x * rsqrt(max(sine2, 1e-30)) - 1.0;
        sum += cross(last - first, here - first) + crossed * more;
        last = here;
    }
    // Twice the vector light of the way from `from` to `to`, by its places less the first: so a small far one keeps its digits.
    // Where it passes the highlight, which may be a small part of a large panel, it is walked in small steps.
    [mutating] void walk(float3 from, float3 to) {
        float2 a = slope(from);
        float mid = 0.0, wide = 1.0, nearest = 1e30;
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
            const float2 b = slope(lerp(from, to, 0.25 * float(k + 1u))), along = b - a;
            const float size2 = max(dot(along, along), 1e-12), at = saturate(-dot(a, along) / size2);
            const float2 off = a + along * at;
            const float off2 = dot(off, off);
            if (off2 < nearest) nearest = off2, mid = 0.25 * (float(k) + at), wide = 0.25 * sqrt((1.0 + off2) / size2);
            a = b;
        }
        static const float kSteps[5] = { -3.0, -1.0, 0.0, 1.0, 3.0 };
        const float even = saturate(5.0 * wide - 0.75);
        [ForceUnroll] for (uint k = 0u; k < 5u; ++k) stride(lerp(from, to, lerp(saturate(mid + kSteps[k] * wide), float(k + 1u) / 6.0, even)));
        stride(to);
    }
};
float drawnOverRectangle(Scattering s, float3 c, float3 x, float3 y, float3 h, out float vh) {
    const float3 n = s.normal, across = cross(n, s.along), v = s.toEye + n * (s.nv - dot(n, s.toEye));
    const float3 corner[4] = { c - x - y, c + x - y, c + x + y, c - x + y };
    const float high[4] = { h.x - h.y - h.z, h.x + h.y - h.z, h.x + h.y + h.z, h.x - h.y + h.z };
    DrawnOutline o = (DrawnOutline)0;
    o.along = s.along, o.across = across, o.n = n, o.v = v, o.less = float3(1.0 / s.widthAlong, 1.0 / s.width, 1.0);
    float3 start = 0.0, last = 0.0;
    bool begun = false;
    for (uint i = 0u; i < 4u; ++i) {
        const float a = high[i], b = high[(i + 1u) & 3u];
        if (a <= 0.0 && b <= 0.0) continue;
        const float3 p = corner[i], q = corner[(i + 1u) & 3u];
        const float3 from = a <= 0.0 ? lerp(p, q, a / (a - b)) : p, to = b <= 0.0 ? lerp(p, q, a / (a - b)) : q;
        if (!begun) begun = true, start = from, o.first = o.last = o.at(from);
        else if (a <= 0.0) o.walk(last, from);  // along the horizon, from where the outline went under it
        o.walk(from, to);
        last = to;
    }
    vh = 0.0;
    if (!begun) return 0.0;
    if (high[0] <= 0.0) o.walk(last, start);
    const float3 w = o.sum * (o.sum.z < 0.0 ? -1.0 : 1.0);
    const float3 m = normalize(s.along * (w.x * s.widthAlong) + across * (w.y * s.width) + n * max(w.z, 1e-30));
    const float nh = max(dot(n, m), 1e-6);
    vh = saturate(dot(v, m));
    const float nl = 2.0 * vh * nh - s.nv;
    if (nl <= 0.0) return 0.0;
    return min(w.z * (0.5 / kLampPi) * 4.0 * vh * nl * drawnVisible(s, v, s.nv, m * (2.0 * vh) - v, nl) / nh, 1.0);
}
#endif

// ---- the gloss of a rectangle, walked ----
//
// One cosine lobe can't follow what GGX sends far beside its highlight, nor at flat angles: there it is several times too much or
// nothing, which a dark or deeply coloured thing shows. So the scattering function itself is summed over the rectangle where the fitted
// lobe isn't near enough, all but what is polished: along lines beside one of its sides, at few places, which lie as thick as the highlight is there. Its height
// falls as 1 / (width^2 + t^2)^2, t the tangent between the normal and the half vector, and the light of a place of the lamp as 1 / r^4
// (its two cosines are nearly even), so that (width^2 + t^2) r^2 is nearly a parabola on every line, and the arc tangent of a place's way
// from its least point, by how wide it is, makes what is summed even. Against the integral, over lamps of all sizes and ways round, near
// and far, some half set: 1 to 3 % off on the mean where the fitted lobe is 15 to 90, and 4 where it is 8.
struct GlossBowl {
    float value, slope, bend;
    float along, as, bs, fs;  // what its bend beside another way takes
    // (width^2 + t^2) r^2 at `p`, from the surface, and how it goes on along `e`: `turn2` is width^2 - 1.
    [ForceInline]
    __init(float3 p, float3 e, float3 n, float3 v, float nv, float turn2) {
        const float r2 = max(dot(p, p), 1e-12), r = sqrt(r2), one = 1.0 / r;
        const float a = max(r + dot(p, v), 1e-6 * r), b = max(dot(p, n) + nv * r, 1e-4 * r), ia = 1.0 / a, ib = 1.0 / b;
        along = dot(p, e);
        const float rs = along * one;
        as = rs + dot(e, v), bs = dot(e, n) + nv * rs;
        const float whole = 2.0 * r * a * ib * ib, m = max(turn2 + whole, turn2 + 1.0);  // 1 + t^2
        fs = rs * one + as * ia - 2.0 * bs * ib;
        const float fss = (one + ia - 2.0 * nv * ib) * (1.0 - rs * rs) * one - rs * rs * one * one - as * as * ia * ia + 2.0 * bs * bs * ib * ib;
        value = m * r2, slope = whole * fs * r2 + 2.0 * m * along;
        bend = whole * (fss + fs * fs) * r2 + 4.0 * whole * fs * along + 2.0 * m;
    }
    // How its slope along `e` goes on along the way of `o`, a bowl at the same place; `skew`, the cosine between the two ways.
    [ForceInline]
    float beside(GlossBowl o, float skew, float3 p, float3 n, float3 v, float nv, float turn2) {
        const float r2 = max(dot(p, p), 1e-12), r = sqrt(r2), one = 1.0 / r;
        const float a = max(r + dot(p, v), 1e-6 * r), b = max(dot(p, n) + nv * r, 1e-4 * r), ia = 1.0 / a, ib = 1.0 / b;
        const float whole = 2.0 * r * a * ib * ib, m = max(turn2 + whole, turn2 + 1.0), both = along * o.along * one * one;
        const float fst = (one + ia - 2.0 * nv * ib) * (skew - both) * one - both * one * one - as * o.as * ia * ia + 2.0 * bs * o.bs * ib * ib;
        return whole * (fst + fs * o.fs) * r2 + 2.0 * whole * (fs * o.along + o.fs * along) + 2.0 * m * skew;
    }
};
// Places on a line from `lo` to `hi`, as thick as the light is that a bowl known at `at` tells of.
struct GlossWalk {
    float middle, wide, first, turn;  // `first`: the tangent there; and the angle from there on
    [ForceInline]
    __init(GlossBowl b, float at, float lo, float hi, float width2) {
        const float c = max(0.5 * b.bend, b.slope * b.slope / (4.0 * b.value) * 1.05 + 1e-3 * width2), off = b.slope / (2.0 * c);
        middle = at - off, wide = sqrt(max(b.value / c - off * off, 1e-12));
        first = (lo - middle) / wide;
        const float last = (hi - middle) / wide;
        turn = angleOf(float4(max(last - first, 0.0)), float4(1.0 + first * last)).x;
    }
    // The place at `share` of the way, and how much of the line it stands for by its weight.
    [ForceInline]
    float at(float share, float weight, out float length) {
        const float angle = turn * share, c = cos(angle), d = sin(angle), t = (first * c + d) / (c - first * d);
        length = weight * turn * wide * (1.0 + t * t);
        return middle + wide * t;
    }
};
// The part of -reach .. reach where `height` + place * `rise` is over 0.
[ForceInline]
float2 overHorizon(float height, float rise, float reach) {
    if (abs(rise) <= 1e-9) return height > 0.0 ? float2(-reach, reach) : float2(0.0);
    const float zero = -height / rise;
    const float2 o = rise > 0.0 ? float2(max(-reach, zero), reach) : float2(-reach, min(reach, zero));
    return o.y > o.x ? o : float2(0.0);
}
static const float kGlossUnseen = 0.004;  // of the matte part: half a code and less
static const float kGlossDark = 0.00015;   // of white: half a code beside black
static const float kFive[5] = { 0.04691008, 0.23076534, 0.5, 0.76923466, 0.95308992 }, kFiveShares[5] = { 0.11846344, 0.23931434, 0.28444444, 0.23931434, 0.11846344 };
static const float kThree[3] = { 0.11270167, 0.5, 0.88729833 }, kThreeShares[3] = { 0.27777778, 0.44444444, 0.27777778 };
// What comes back of a rectangle's light, by the first bounce. `way`: about where the middle of what is seen of it lies, of any length;
// `held`: how much of the lobe that is. With less than `least` in it nothing is walked, and it is less than 0. `disc`: of the rectangle, a
// square, there is the disc that fits into it alone, which is how a ball is seen.
#ifdef PER_PIXEL
PER_PIXEL
#endif
float3 glossOverRectangle(Scattering s, float3 c, float3 x, float3 y, float3 h, float3 way, float held, float least, bool disc) {
    const float3 n = s.normal, v = s.toEye + n * (s.nv - dot(n, s.toEye));
    float2 reach = float2(length(x), length(y));
    float3 e1 = x / max(reach.x, 1e-20), e2 = y / max(reach.y, 1e-20);
    float2 rise = h.yz / max(reach, float2(1e-20));
    const float width2 = s.width * s.width, turn2 = width2 - 1.0;
    const float3 facing = cross(e1, e2);
    // The middle, on the lamp and over the horizon.
    const float across = dot(way, facing);
    const float3 on = way * (dot(c, facing) / (abs(across) < 1e-6 ? 1e-6 : across)) - c;
    const float skew = dot(e1, e2);
    float2 to = float2(dot(on, e1), dot(on, e2));
    to = clamp((to - skew * to.yx) / max(1.0 - skew * skew, 1e-6), -reach, reach);
    const float2 highest = float2(rise.x > 0.0 ? reach.x : -reach.x, rise.y > 0.0 ? reach.y : -reach.y);
    const float height = h.x + dot(to, rise), top = h.x + dot(highest, rise);
    to += (highest - to) * saturate((0.02 * top - height) / max(top - height, 1e-9));
    const float3 middle = c + e1 * to.x + e2 * to.y;
    GlossBowl one = GlossBowl(middle, e1, n, v, s.nv, turn2), other = GlossBowl(middle, e2, n, v, s.nv, turn2);
    // About how much it is at the most: as high as there, over what the highlight covers of the lamp.
    const float r2 = dot(middle, middle), r = sqrt(r2), wide2 = 2.0 * one.value / sqrt(max(one.bend * other.bend, 1e-20));
    const float t2 = one.value / (r2 * width2), nl = max(dot(middle, n) / r, 0.0), rises = 1.0 - sqrt(saturate(0.5 + 0.5 * dot(middle, v) / r)), rises2 = rises * rises;
    const float most = ggxVisible(s.nv, nl, s.width) * nl / (kLampPi * width2 * t2 * t2) * abs(dot(middle, facing)) / (r2 * r) * min(4.0 * reach.x * reach.y, 4.0 * wide2);
    if (most * lerp(max(s.f0.r, max(s.f0.g, s.f0.b)), 1.0, rises2 * rises2 * rises) < least) return float3(-1.0);
    // Its lines go the way that it is narrower in.
    if (other.bend > one.bend) {
        const float3 e = e1;
        e1 = e2, e2 = e;
        const GlossBowl b = one;
        one = other, other = b;
        reach = reach.yx, rise = rise.yx, to = to.yx;
    }
    // Where the lamp holds much of the highlight, that lies as a ridge across the lines: they are asked for along it.
    float leans = 0.0;
    if (held > 0.1 && abs(to.x) < reach.x * 0.99999 && one.bend > 0.0) {
        const float mixed = one.beside(other, skew, middle, n, v, s.nv, turn2);
        leans = clamp(-mixed / one.bend, -9.0, 9.0) * smoothstep(0.1, 0.4, held);
        other.slope += leans * one.slope, other.bend += leans * (2.0 * mixed + leans * one.bend);
    }
    const float2 lines = overHorizon(h.x + abs(rise.x) * reach.x, rise.y, reach.y);
    const GlossWalk over = GlossWalk(other, to.y, lines.x, lines.y, width2);
    float2 sum = 0.0;  // by a mirror that sends all back, and what Fresnel's rise takes of that
    for (uint i = 0u; i < 5u; ++i) {
        float share;
        const float line = over.at(kFive[i], kFiveShares[i], share);
        const float2 part = overHorizon(h.x + line * rise.y, rise.x, disc ? sqrt(max(reach.x * reach.x - line * line, 0.0)) : reach.x);
        if (part.y <= part.x) continue;
        const float3 p = c + e2 * line;
        const float start = clamp(to.x + leans * (line - to.y), part.x, part.y);
        const GlossWalk along = GlossWalk(GlossBowl(p + e1 * start, e1, n, v, s.nv, turn2), start, part.x, part.y, width2);
        for (uint k = 0u; k < 3u; ++k) {
            float length;
            const float3 q = p + e1 * along.at(kThree[k], kThreeShares[k], length);
            const float near = rsqrt(max(dot(q, q), 1e-20));
            const float3 l = q * near, half = normalize(l + v);
            const float cosine = max(dot(l, n), 0.0), g = 1.0 - saturate(dot(half, v)), g2 = g * g;
            const float back = ggxHeight(saturate(dot(half, n)), s.width) * ggxVisible(s.nv, cosine, s.width) * cosine * abs(dot(l, facing)) * near * near * share * length;
            sum += back * float2(1.0, g2 * g2 * g);
        }
    }
    sum = min(sum, float2(1.0));
    return s.f0 * (sum.x - sum.y) + s.f90 * sum.y;
}

// What of a lamp's gloss is to be walked. Told apart from the lamps' own functions, so that a kernel has the walk once for all kinds.
struct GlossAsked {
    float3 c, x, y, h, way;
    float held, least;
    bool disc;
    float3 rest, counts;  // the mirrored part is `rest` + `counts` times what the walk gives; `counts` 0: there is nothing to walk
};
GlossAsked asksNothing() {
    GlossAsked o = {};
    return o;
}
// How much of a lamp's gloss the fitted lobe keeps, by the highlight's width: of what is polished, where it is within a few hundredths; and
// of a panel that is seen along its own plane (`lean`, the sine of how far from that), whose near and far ends no such places tell apart.
float fittedShare(float width, float lean) { return max(1.0 - smoothstep(0.015, 0.03, width), 1.0 - smoothstep(0.01, 0.04, lean)); }

// A rectangle of even luminance, one-sided (light leaves it against cross(x, y)) or two-sided.
//   Diffuse: exact.
//   Mirrored: the lobe over the rectangle, exact for the lobe (fit_lobes.py says how near that is to GGX).
[ForceInline]
LampLight rectangleLight(Scattering s, Lobe lobe, float3 middle, float3 x, float3 y, bool twoSided, float3 luminance, inout GlossAsked asked) {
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
#ifdef LAMPS_LAYERS
    if (s.widthAlong > 0.0) {
        float vh;
        const float back = drawnOverRectangle(s, c, x, y, h, vh);
        const float g = 1.0 - vh, g2 = g * g;
        o.mirrored = (s.f0 + (s.f90 - s.f0) * (g2 * g2 * g)) * lobe.bounces * back;
        return o;
    }
#endif
    float3 lc = float3(dot(lobe.row0, c), dot(lobe.row1, c), dot(lobe.row2, c));
    float3 lx = float3(dot(lobe.row0, x), dot(lobe.row1, x), dot(lobe.row2, x));
    float3 ly = float3(dot(lobe.row0, y), dot(lobe.row1, y), dot(lobe.row2, y));
    float3 flux = fluxAbove(lc, lx, ly, float3(lc.z, lx.z, ly.z), float3(0.0, 0.0, 1.0));
    // Of a lamp that has set, the fitted lobe still holds up to lobe.below. That much goes over the last eighth of the
    // lamp, so that nothing ends in a line there; a polished lobe has next to nothing below and keeps its edges.
    float3 mirrored = lobeFresnel(s, lobe, flux, flux.z) * saturate(flux.z - lobe.below * (1.0 - saturate(4.0 * top / max(reach, 1e-30))));
    o.mirrored = mirrored * lobe.bounces;
#ifndef LAMPS_FITTED  // a kernel that asks how bright a lamp is about, or of what a mirror shows, doesn't need the rest
    // The fitted lobe has what is polished; the rest is walked, where it would be seen beside the matte part.
    const float3 plane = cross(x, y);
    const float fitted = fittedShare(s.width, abs(side) * rsqrt(max(dot(plane, plane) * dot(c, c), 1e-30)));
    if (fitted < 1.0 && lobe.whole > 0.0) {
        asked.c = c, asked.x = x, asked.y = y, asked.h = h, asked.way = wayInLobe(lobe, flux), asked.held = flux.z, asked.disc = false;
        const float dark = kGlossDark / max(max(luminance.r, max(luminance.g, luminance.b)), 1e-9);
        asked.least = max(max(dot(o.diffuse, float3(1.0 / 3.0)) * kGlossUnseen, dark) - dot(mirrored, float3(1.0 / 3.0)), 0.0);
        asked.rest = o.mirrored * fitted, asked.counts = lobe.bounces * (1.0 - fitted);
    }
#endif
    return o;
}
[ForceInline]
LampLight rectangleLight(Scattering s, Lobe lobe, float3 middle, float3 x, float3 y, bool twoSided, float3 luminance) {
    GlossAsked unused = asksNothing();
    return rectangleLight(s, lobe, middle, x, y, twoSided, luminance, unused);
}

// ---- a ball ----------------------------------------------------------------------------------------------------------

// What a pixel covers of a surface: its two sides on the surface's plane. Nothing: a point.
struct PixelOn {
    float3 across, down;
};
[ForceInline]
PixelOn pointOn() {
    PixelOn o;
    o.across = o.down = float3(0.0);
    return o;
}

// How much of a ball's light falls on a surface, by what a surface that faces it gets, where nothing cuts it: `nl`, the cosine
// of the way to its middle, as long as all of it is above the surface's horizon, and less where that cuts it. `s2`: the
// square of the sine of the angle that its radius is seen under. Exact.
[ForceInline]
float ballCosine(float nl, float s2) {
    const float s = sqrt(s2), u = nl / s;
    if (u >= 1.0) return nl;
    if (u <= -1.0) return 0.0;
    const float c = sqrt(1.0 - s2), q = s * sqrt(1.0 - u * u) / c, q2 = q * q;
    // The angle whose tangent is q, less q: from its own terms where these are nearly one.
    const float less = q > 0.4 ? atan(q) - q : q * q2 * (-1.0 / 3.0 + q2 * (0.2 + q2 * (-1.0 / 7.0 + q2 * (1.0 / 9.0 - q2 * (1.0 / 11.0)))));
    return max(nl * acos(clamp(-u * c * rsqrt(max(1.0 - nl * nl, 1e-12)), -1.0, 1.0)) + q + less / s2, 0.0) * (1.0 / kLampPi);
}

// What of its light a cone lets go along `way`, unit, from its middle: 1 inside, 0 outside, a smooth step over the cosine
// between, and the mean of that over the pixel, or a sharp rim would be a line of steps. `x` is the lamp's axis, `y` its rim.
[ForceInline]
float smoothStepSum(float t) { return t <= 0.0 ? 0.0 : t >= 1.0 ? t - 0.5 : t * t * t * (1.0 - 0.5 * t); }
[ForceInline]
float coneLets(Lamp lamp, float3 way, float one, PixelOn pixel) {
    // Twice what the cosine is less than 1, from the difference, which keeps a narrow cone's digits.
    const float3 off = way - lamp.x;
    const float cosine = dot(way, lamp.x), in = lamp.y.x - dot(off, off);
    const float2 turns = 2.0 * one * float2(dot(pixel.across, lamp.x) - cosine * dot(pixel.across, way), dot(pixel.down, lamp.x) - cosine * dot(pixel.down, way));
    const float half = 0.5 * length(turns), gap = max(lamp.y.y, 1e-9);
    if (half < 0.02 * gap || half <= 0.0) {
        const float t = saturate(in / gap);
        return lamp.y.y > 0.0 ? t * t * (3.0 - 2.0 * t) : (in >= 0.0 ? 1.0 : 0.0);
    }
    const float low = (in - half) / gap, high = (in + half) / gap;
    if (low >= 1.0) return 1.0;
    if (high <= 0.0) return 0.0;
    return saturate((smoothStepSum(high) - smoothStepSum(low)) * gap / (2.0 * half));
}

// The mirrored part of a wide ball is found as a rectangle's is.
// That of a narrow one is a disc's, which is exact there and keeps the outline that a polished surface shows. By the square of
// the sine of its half angle, 15 to 25 degrees: from there on, and at which the first alone counts.
static const float kWideFrom = 0.067, kWideAt = 0.18;

// How a ball is seen from a surface.
struct BallSeen {
    float3 way;             // to its middle, unit
    float nl, s2, sine, cosine;  // of the way to the normal; of the angle that its radius is seen under, `s2` the sine's square
    float3 light;           // what a surface that faces it gets
};
[ForceInline]
bool seesBall(Scattering s, Lamp lamp, PixelOn pixel, out BallSeen b) {
    b = (BallSeen)0;
    const float3 to = lamp.at - s.position;
    const float real2 = max(dot(to, to), 1e-30), r2 = lamp.size * lamp.size;
    // A point inside it gets what the ball's own surface has there.
    const float one = rsqrt(real2), one2 = 1.0 / max(real2, r2 * 1.0001), s2 = clamp(r2 * one2, 1e-8, 0.9999);
    const float3 l = to * one;
    const float nl = dot(s.normal, l), sine = sqrt(s2), cosine = sqrt(1.0 - s2);
    if (nl <= -sine) return false;
    float lets = 1.0;
    if ((lamp.flags & kLampCone) != 0u) {
        lets = coneLets(lamp, -l, one, pixel);
        if (lets <= 0.0) return false;
    }
    b.way = l, b.nl = nl, b.s2 = s2, b.sine = sine, b.cosine = cosine;
    b.light = lamp.light * (one2 * lets);
    return true;
}
// How much of a ball's light a lobe that is a cosine's, moved by a matrix, holds, times `part`: exact for the lobe. `fills`: the share
// of the lobe that the whole ball would fill, were there no horizon: one that the horizon cuts is still seen under many ways, whose
// Fresnel shares are far apart (lobeFresnel).
[ForceInline]
float lobeOverBall(Lobe lobe, BallSeen ball, float part, out float3 w, out float fills) {
    const float3 l = ball.way;
    const float3 a = normalize(abs(l.x) < 0.7 ? float3(0.0, l.z, -l.y) : float3(-l.z, 0.0, l.x)), b = cross(l, a);
    const float3 p = float3(dot(lobe.row0, l), dot(lobe.row1, l), dot(lobe.row2, l)) * ball.cosine;
    const float3 pa = float3(dot(lobe.row0, a), dot(lobe.row1, a), dot(lobe.row2, a)) * ball.sine;
    const float3 pb = float3(dot(lobe.row0, b), dot(lobe.row1, b), dot(lobe.row2, b)) * ball.sine;
    const EllipseLight e = ellipseLight(p, pa, pb);
    const float length1 = rsqrt(max(dot(e.w, e.w), 1e-30));
    // As a vector it is that of a ball so large and so high over the lobe's floor, which cuts it alike.
    const float flux = clamp(e.size * abs(e.away) * sqrt(e.scale) * length1 / e.mu, 1e-8, 0.9999);
    w = e.w, fills = flux;
    return flux * ballCosine(e.w.z * length1, flux) * part / (kLampPi * ball.s2);
}

// An evenly bright ball. `intensity`: what a surface at one metre that faces it gets.
[ForceInline]
LampLight ballLight(Scattering s, Lobe lobe, Lamp lamp, PixelOn pixel, inout GlossAsked asked) {
    BallSeen ball;
    if (!seesBall(s, lamp, pixel, ball)) return noLight();
    const float3 l = ball.way;
    const float nl = ball.nl, s2 = ball.s2, sine = ball.sine, cosine = ball.cosine;
    LampLight o;
    o.light = ball.light;
    o.cosine = 1.0;
    o.diffuse = matteOfLamp(lobe.matte) * ballCosine(nl, s2);
    o.mirrored = 0.0;
    // And that of one that the surface's horizon cuts, or nearly: a disc knows no horizon.
#ifdef LAMPS_LAYERS  // a streak keeps its shape under a ball of any width: to 1 % of its top
    const float wide = s.widthAlong > 0.0 ? 0.0 : max(smoothstep(kWideFrom, kWideAt, s2), 1.0 - smoothstep(1.0, 1.5, nl / sine));
#else
    const float wide = max(smoothstep(kWideFrom, kWideAt, s2), 1.0 - smoothstep(1.0, 1.5, nl / sine));
#endif
    if (wide < 1.0) {
        const float chord2 = 2.0 * s2 / (1.0 + cosine);
        float vh;
        const float disc = glossOverDisc(s, l, nl, sqrt(chord2), vh);  // of the disc's own area, which is less than its sine's square says
        const float g = 1.0 - vh, g2 = g * g;
        o.mirrored = (s.f0 + (s.f90 - s.f0) * (g2 * g2 * g)) * lobe.bounces * (disc * (chord2 / s2) * (1.0 - wide));
    }
    if (wide > 0.0) {
        float3 w;
        float fills;
        const float over = lobeOverBall(lobe, ball, wide, w, fills);
        const float3 lobes = lobeFresnel(s, lobe, w, fills) * over;
#ifndef LAMPS_FITTED
        const float fitted = fittedShare(s.width, 1.0);
        if (fitted < 1.0 && lobe.whole > 0.0) {  // as a rectangle's, over the disc of ways to it
            const float3 a = normalize(abs(l.x) < 0.7 ? float3(0.0, l.z, -l.y) : float3(-l.z, 0.0, l.x));
            asked.c = l * cosine, asked.x = a * sine, asked.y = cross(l, a) * sine, asked.disc = true;
            asked.h = float3(nl * cosine, dot(s.normal, asked.x), dot(s.normal, asked.y)), asked.way = wayInLobe(lobe, w), asked.held = fills;
            const float dark = kGlossDark / max(max(o.light.r, max(o.light.g, o.light.b)), 1e-9);
            asked.least = max(max(dot(o.diffuse, float3(1.0 / 3.0)) * kGlossUnseen, dark) - dot(lobes, float3(1.0 / 3.0)), 0.0) * (kLampPi * s2);
            asked.rest = o.mirrored + lobes * lobe.bounces * fitted, asked.counts = lobe.bounces * ((1.0 - fitted) * wide / (kLampPi * s2));
        }
#endif
        o.mirrored += lobes * lobe.bounces;
    }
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

// A sky's two colours above the horizon, of which one can be below 0 (cpp/eval's as_sky: a line fitted to a picture, right for
// what a matte surface sums up): as light that can be seen on its own, with the same mean. Two that are light stay as they are.
[ForceInline]
void asMirrored(inout float3 overhead, inout float3 horizon) {
    const float3 over = max(overhead + min(horizon, 0.0), 0.0);
    horizon = max(horizon + min(overhead, 0.0), 0.0);
    overhead = over;
}
// The sky a ray sees: one colour below the horizon; above it, from the horizon's to the one overhead evenly with the
// sine of the height.
[ForceInline]
float3 skyRadiance(float up, float3 overhead, float3 horizon, float3 below) {
    asMirrored(overhead, horizon);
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
    asMirrored(overhead, horizon);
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
bool lampsNeedShape(uint kinds) { return (kinds & (1u << kLampRectangle | 1u << kLampSky | 1u << kLampSphere)) != 0u; }

[ForceInline]
bool isLamp<let KINDS : uint>(Lamp lamp, uint kind) {
    const uint bit = 1u << kind;
    return (KINDS & bit) != 0u && (KINDS == bit || lamp.kind == kind);
}

// The light of one lamp. KINDS names the kinds that can come; the others cost nothing. With one kind alone nothing is
// asked of lamp.kind. `pixel`: read for a ball's cone alone. `asked`: what of its gloss lampLight has still to add.
[ForceInline]
LampLight lampAlone<let KINDS : uint>(Scattering s, Lobe lobe, Lamp lamp, PixelOn pixel, inout GlossAsked asked) {
#ifdef LAMPS_LAYERS
    if (isLamp<KINDS>(lamp, kLampDirectional) && s.widthAlong > 0.0) return discLight(s, lobe, lamp.at, 0.0, lamp.light);
#endif
    if (isLamp<KINDS>(lamp, kLampDirectional)) return directionLight(s, lobe, lamp.at, lamp.light);
    if (isLamp<KINDS>(lamp, kLampSun)) return discLight(s, lobe, lamp.at, lamp.size, lamp.light);
    if (isLamp<KINDS>(lamp, kLampRectangle))
        return rectangleLight(s, lobe, lamp.at, lamp.x, lamp.y, (lamp.flags & kLampTwoSided) != 0u, lamp.light, asked);
    if (isLamp<KINDS>(lamp, kLampSky)) return skyLight(s, lobe, lamp.light, lamp.x, lamp.y);
    if (isLamp<KINDS>(lamp, kLampEven)) return evenLight(s, lobe, lamp.light);
    if (isLamp<KINDS>(lamp, kLampSphere)) return ballLight(s, lobe, lamp, pixel, asked);
    return noLight();
}
// And with the parts of its light that it gives less of (package.fbs, LightSpecular).
[ForceInline]
LampLight lampLight<let KINDS : uint>(Scattering s, Lobe lobe, Lamp lamp, PixelOn pixel) {
    GlossAsked asked = asksNothing();
    LampLight o = lampAlone<KINDS>(s, lobe, lamp, pixel, asked);
#ifndef LAMPS_FITTED
    if ((KINDS & (1u << kLampRectangle | 1u << kLampSphere)) != 0u && asked.counts.x > 0.0) {
        const float3 walked = glossOverRectangle(s, asked.c, asked.x, asked.y, asked.h, asked.way, asked.held, asked.least, asked.disc);
        if (walked.x >= 0.0) o.mirrored = asked.rest + walked * asked.counts;
    }
#endif
    if ((lamp.flags & kLampLessMatte) != 0u) o.diffuse *= lamp.less;
    if ((lamp.flags & kLampLessMirrored) != 0u) o.mirrored *= lamp.less;
    return o;
}
[ForceInline]
LampLight lampLight<let KINDS : uint>(Scattering s, Lobe lobe, Lamp lamp) { return lampLight<KINDS>(s, lobe, lamp, pointOn()); }
