// The ways along which a surface (lamps.slang's Scattering) sends light on, for whatever follows light from place to place: one
// taken at random about as thickly as light goes there, how thickly it lay, and what of the light along any way the
// surface sends to the eye. The same function as the lamps' (lampLight): GGX with what bounces more than once, and
// under it the matte part; and of a thin sheet, by the cosine to its other side, what it scatters of the light there, and what of that
// light keeps its way, which is GGX again, sent through (lamps.slang, straightOn).
#pragma once
#include "lamps.slang"

// Axes with the normal last. They turn smoothly with it everywhere but at one way.
float3x3 axesAbout(float3 normal) {
    static const float3 kFrom = float3(0.31021723, -0.57039942, 0.76053256), kAcross = float3(0.8784839, 0.47777195, 0), kDown = float3(-0.36336112, 0.66811561, 0.6492998);
    const float3 to = (kFrom + normal) / max(1.0 + dot(kFrom, normal), 1e-5);
    return float3x3(kAcross - to * dot(kAcross, normal), kDown - to * dot(kDown, normal), normal);
}

struct Ways {
    float3x3 axes;
    float3 eye;       // in them
    float3 f0;
    float f90;
    float3 matte;     // over pi
    float3 bounces;
    float width;
    float under;      // Smith's sum for the eye
    float mirrored;   // the share of the ways that are taken by the lobe; the others lie as the cosine does
    float3 past;      // over pi, of what comes to a sheet's other side
    float beyond;     // the share of all ways that go there: 0 for what is no sheet
    float3 straight;  // what of that light keeps its way, with what bounces more than once,
    float wide, less; // in a lobe so wide, and Smith's sum for the eye by that
    float keeps;      // the share of the ways beyond that it takes
    float3 across;    // of even light there, all that it sends
};
float smithSum(float width, float z) { return .5 * sqrt(1.0 + width * width * max(1.0 / (z * z) - 1.0, 0.0)) - .5; }
Ways waysOf(Scattering s, Lobe lobe) {
    Ways o;
    o.axes = axesAbout(s.normal);
    const float3 eye = mul(o.axes, s.toEye);
    o.eye = normalize(float3(eye.xy, max(eye.z, 1e-4)));
    o.f0 = s.f0, o.f90 = s.f90, o.matte = lobe.matte / kLampPi, o.bounces = lobe.bounces, o.width = s.width;
    o.under = smithSum(s.width, o.eye.z);
    const float glint = dot(lobe.reflected * lobe.bounces, float3(1)), even = dot(max(lobe.matte, 0.0), float3(1));
    o.mirrored = even <= 1e-4 * glint ? 1.0 : clamp(glint / (glint + even), .1, .9);
    const float3 through = any(s.through > 0.0) ? matteShare(s.through, lobe.reflected) : 0.0;
    o.straight = 0.0, o.wide = 1.0, o.less = 0.0, o.keeps = 0.0;
    float straight = 0.0;
    o.across = through;
    if (any(s.straight > 0.0)) {
        const Lobe on = lobeOf(straightOn(s));
        o.straight = matteShare(s.straight, lobe.reflected) * on.bounces, o.wide = s.straightWidth, o.less = smithSum(s.straightWidth, o.eye.z);
        straight = dot(max(o.straight * on.reflected, 0.0), float3(1)), o.across += o.straight * on.reflected;
    }
    const float evenly = dot(max(through, 0.0), float3(1)), past = evenly + straight;
    o.past = through / kLampPi, o.beyond = past > 0.0 ? clamp(past / (glint + even + past), .1, .9) : 0.0;
    if (straight > 0.0) o.keeps = evenly <= 1e-4 * straight ? 1.0 : clamp(straight / past, .1, .9);
    return o;
}

// What of the light along `way` goes to the eye, times that way's cosine, in its two parts, since a light may give each another share of
// it; and how thickly the ways that `taken` gives lie there, to the unit of solid angle. Nothing where the way is behind what is no sheet.
struct Sends {
    float3 matte, mirrored;
    float density;
    float3 light() { return mirrored + matte; }
    // Of a lamp's light (package.fbs, LightSpecular).
    float3 of(Lamp l) {
        return mirrored * ((l.flags & kLampLessMirrored) != 0u ? l.less : 1.0) + matte * ((l.flags & kLampLessMatte) != 0u ? l.less : 1.0);
    }
};
float lobeAt(float width, float3 eye, float3 half) {  // D / (4 n.v)
    const float a2 = width * width, d = half.z * half.z * a2 + dot(half.xy, half.xy);  // the usual form's 1 is lost beside a mirror's a2
    return a2 / (kLampPi * d * d) / (4.0 * eye.z);
}
Sends sendsAlong(Ways w, float3 way) {
    Sends o = { 0.0, 0.0, 0.0 };
    float3 to = mul(w.axes, way);
    if (to.z < 0.0 && w.beyond > 0.0) {
        to.z = -to.z;
        o.matte = w.past * to.z, o.density = (1.0 - w.keeps) * to.z / kLampPi;
        if (w.keeps > 0.0) {
            const float seen = lobeAt(w.wide, w.eye, normalize(to + w.eye));
            o.mirrored = w.straight * (seen / (1.0 + w.less + smithSum(w.wide, to.z))), o.density += w.keeps * seen / (1.0 + w.less);
        }
        o.density *= w.beyond;
        return o;
    }
    if (to.z <= 0.0) return o;
    const float3 half = normalize(to + w.eye);
    const float seen = lobeAt(w.width, w.eye, half);
    const float edge = 1.0 - saturate(dot(w.eye, half)), edge2 = edge * edge;
    const float3 fresnel = w.f0 + (w.f90 - w.f0) * (edge2 * edge2 * edge);
    o.mirrored = fresnel * w.bounces * (seen / (1.0 + w.under + smithSum(w.width, to.z))), o.matte = w.matte * to.z;
    o.density = w.mirrored * seen / (1.0 + w.under) + (1.0 - w.mirrored) * to.z / kLampPi;
    if (w.beyond > 0.0) o.density *= 1.0 - w.beyond;
    return o;
}
// One of the ways, by three numbers from 0 to 1: by the slopes that the eye sees (Dupuy and Benyoub, "Sampling Visible GGX Normals with
// Spherical Caps", 2023), or by the cosine. False where the slope sends it into the surface, which is a way that brings nothing.
float3 lobeWay(float width, float3 eye, float2 of) {
    const float turn = 2.0 * kLampPi * of.x;
    const float3 stretched = normalize(float3(eye.xy * width, eye.z));
    const float z = (1.0 - of.y) * (1.0 + stretched.z) - stretched.z, side = sqrt(saturate(1.0 - z * z));
    const float3 c = float3(side * cos(turn), side * sin(turn), z) + stretched;
    const float3 slope = normalize(float3(c.xy * width, max(c.z, 1e-9)));
    return 2.0 * dot(eye, slope) * slope - eye;
}
bool taken(Ways w, float3 of, out float3 way) {
    float3 to;
    const float turn = 2.0 * kLampPi * of.x;
    if (w.beyond > 0.0) {
        if (of.z < w.beyond) {
            if (of.z < w.beyond * w.keeps) {
                to = lobeWay(w.wide, w.eye, of.xy);
                way = normalize(mul(float3(to.xy, -to.z), w.axes));
                return to.z > 0.0;
            }
            const float r = sqrt(of.y);
            way = normalize(mul(float3(r * cos(turn), r * sin(turn), -sqrt(max(1.0 - of.y, 0.0))), w.axes));
            return of.y < 1.0;
        }
        of.z = (of.z - w.beyond) / (1.0 - w.beyond);
    }
    if (of.z < w.mirrored) {
        to = lobeWay(w.width, w.eye, of.xy);
    } else {
        const float r = sqrt(of.y);
        to = float3(r * cos(turn), r * sin(turn), sqrt(max(1.0 - of.y, 0.0)));
    }
    way = normalize(mul(to, w.axes));
    return to.z > 0.0;
}

// A lamp's light from one of its places, or from one of its directions: the way there from `at`, how far off it is, its radiance along
// that way, and how thickly such ways lie. A sun without a width has one way, and its light is `radiance` with no density.
struct LampWay {
    float3 way;
    float far;      // 1e6 for what is no place
    float3 radiance;
    float density;  // 0: there is one way alone
};
static const float kBeyond = 1e6;
float sunWide(Lamp l) { return kLampPi * l.size * l.size; }  // the solid angle of its disc, `size` a chord
float3 sunRadiance(Lamp l) { return l.light / (sunWide(l) * (1.0 - .25 * l.size * l.size)); }
bool shinesTo(Lamp l, float3 way) { return (l.flags & kLampTwoSided) != 0u || dot(way, cross(l.x, l.y)) > 0.0; }
// A ball from a place, as ballLight has it: the ways to what is seen of it fill a disc about the way to its middle.
struct BallFrom {
    float3 middle;    // the way there
    float square;     // how far off that is, squared; from inside, as from its own surface
    float chord2;     // the disc's radius as a chord of the unit sphere, squared
    float3 radiance;  // along each of these ways
    float far(float less) {  // how far off it begins, along a way whose cosine to the middle's is so much less than 1
        return max(sqrt(square) * (1.0 - less) - sqrt(max(chord2 * (1.0 - .25 * chord2) - less * (2.0 - less), 0.0) * square), 0.0);
    }
    float density() { return 1.0 / (kLampPi * chord2); }
};
BallFrom ballFrom(Lamp l, float3 at) {
    BallFrom o;
    const float3 to = l.at - at;
    const float real2 = max(dot(to, to), 1e-30), r2 = l.size * l.size, one = rsqrt(real2);
    o.middle = to * one, o.square = max(real2, r2 * 1.0001);
    const float s2 = clamp(r2 / o.square, 1e-8, .9999);
    o.chord2 = 2.0 * s2 / (1.0 + sqrt(1.0 - s2));
    o.radiance = l.light * (((l.flags & kLampCone) != 0u ? coneLets(l, -o.middle, one, pointOn()) : 1.0) / (o.square * kLampPi * s2));
    return o;
}
LampWay lampWay(Lamp l, float3 at, float2 of) {
    LampWay o = { 0.0, kBeyond, 0.0, 0.0 };
    if (l.kind == kLampRectangle) {
        const float3 to = l.at + l.x * (2.0 * of.x - 1.0) + l.y * (2.0 * of.y - 1.0) - at, across = cross(l.x, l.y);
        o.far = max(length(to), 1e-9), o.way = to / o.far;
        o.density = o.far * o.far / max(4.0 * abs(dot(o.way, across)), 1e-20);
        if (shinesTo(l, o.way)) o.radiance = l.light;
    } else if (l.kind == kLampSun) {
        const float down = of.x * .5 * l.size * l.size, side = sqrt(max(down * (2.0 - down), 0.0)), turn = 2.0 * kLampPi * of.y;
        o.way = normalize(mul(float3(side * cos(turn), side * sin(turn), 1.0 - down), axesAbout(l.at)));
        o.radiance = sunRadiance(l), o.density = 1.0 / sunWide(l);
    } else if (l.kind == kLampSphere) {
        const BallFrom ball = ballFrom(l, at);
        const float less = of.x * .5 * ball.chord2, side = sqrt(max(less * (2.0 - less), 0.0)), turn = 2.0 * kLampPi * of.y;
        o.way = normalize(mul(float3(side * cos(turn), side * sin(turn), 1.0 - less), axesAbout(ball.middle)));
        o.far = ball.far(less), o.radiance = ball.radiance, o.density = ball.density();
    } else if (l.kind == kLampDirectional) {
        o.way = l.at, o.radiance = l.light;
    }
    return o;
}
// The same of the light that comes along a way which was taken for another reason. False where that lamp is not there.
bool lampAlong(Lamp l, float3 at, float3 way, out LampWay o) {
    o = { way, kBeyond, 0.0, 0.0 };
    if (l.kind == kLampRectangle) {
        const float3 across = cross(l.x, l.y), to = l.at - at;
        const float along = dot(way, across);
        if (abs(along) < 1e-20 || !shinesTo(l, way)) return false;
        o.far = dot(to, across) / along;
        const float3 on = way * o.far - to;
        if (o.far <= 0.0 || abs(dot(on, l.x)) > dot(l.x, l.x) || abs(dot(on, l.y)) > dot(l.y, l.y)) return false;
        o.radiance = l.light, o.density = o.far * o.far / (4.0 * abs(along));
        return true;
    }
    if (l.kind == kLampSphere) {
        const BallFrom ball = ballFrom(l, at);
        const float3 off = way - ball.middle;
        const float chord2 = dot(off, off);
        if (chord2 > ball.chord2) return false;
        o.far = ball.far(.5 * chord2), o.radiance = ball.radiance, o.density = ball.density();
        return true;
    }
    const float3 off = way - l.at;
    if (l.kind != kLampSun || dot(off, off) > l.size * l.size) return false;  // chords
    o.radiance = sunRadiance(l), o.density = 1.0 / sunWide(l);
    return true;
}
