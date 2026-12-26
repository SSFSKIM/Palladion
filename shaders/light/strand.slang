// How a strand of hair or a fibre answers light, as the 3D light page has it ("Hair and fibres",
// docs/doperpowers/specs/2026-12-24-3d-light-definition.md): the model of Chiang, Bitterli, Tappan and Burley ("A Practical and
// Controllable Hair and Fur Model for Production Path Tracing", 2016), as pbrt-v4 has it. Light that meets a strand is thrown
// back by its outside (p = 0), or goes through it (1), or through it, off its far wall and out (2), and the rest of it (3)
// comes out evenly about it. Each part is one lobe along the strand times one about it.
//
// Two forms of the same function:
// - at one place across the strand (`h`), for a strand wide enough to see its sides, and for whatever follows light by paths;
// - the mean over its width, for one that is narrower than a pixel. About it that mean has no closed form, so it is a table for
//   each look, made on the GPU (strandCell). What makes it small: over the width of a strand the way that light takes inside is so
//   nearly one length at each angle that the colour can be left out of the table (strandCellParts): over a roughness of .045 to 1
//   and every colour that is off by .0008 of its peak in white for the light that goes through, by .0023 for the second glint, and
//   for the rest by .0012 of the light. In white it is the sum over the width to .0001 of the peak, off the outside to .0005.
//
// Ways are unit and point away from the strand. A light's cosine to the strand is in what these give: they are f |cos|, whose
// integral over all ways of an even light of 1 is what the strand sends back, 1 for a white one.
#pragma once

static const float kStrandPi = 3.14159265358979, kStrandIndex = 1.55;

// What is the same all over a thing: its widths, how its scales tilt, how much of a white glint it has.
struct Strand {
    float4 along;   // the variance of each part's lobe along the strand
    float about;    // the logistic's width about it
    float within;   // and what of the logistic lies within one turn
    float specular;
    float perLog;   // 1 over the number by which a colour's logarithm is what the strand takes away
    float2 lean[4]; // the sine and cosine by which each part's lobe leans along it
};
float strandBelow(float x, float s) { return 1.0 / (1.0 + exp(-x / s)); }
// The cosine of an angle whose sine is this, or the other way about: exact near 1 too, where 1 - x x has lost it.
float strandCosine(float sine) { return sqrt(max((1.0 - sine) * (1.0 + sine), 0.0)); }
// The angle of a sine, by polynomials fitted to it within 2e-7 of itself, as a driver's own may be off by .0005: a hundredth of a
// narrow lobe's peak. The first is for sines up to what the index leaves of any, 1 / 1.55.
float strandAngleInside(float sine) {
    const float z = sine * sine;
    return sine + sine * z * (0.166686531 + z * (0.0743642846 + z * (0.0511272689 + z * (0.00267342494 + z * 0.0705859748))));
}
float strandAngle(float sine) {
    const float a = min(abs(sine), 1.0), z = a > 0.5 ? 0.5 - 0.5 * a : a * a, r = a > 0.5 ? sqrt(z) : a;
    const float o = r + r * z * (0.1666558 + z * (0.075405312 + z * (0.0400349865 + z * 0.0499531084)));
    const float angle = a > 0.5 ? 0.5 * kStrandPi - 2.0 * o : o;
    return sine < 0.0 ? -angle : angle;
}
Strand strandOf(float roughness, float tilt, float specular) {
    Strand o;
    const float b = clamp(roughness, 0.04472136, 1.0), b2 = b * b, b4 = b2 * b2, b16 = (b4 * b4) * (b4 * b4), b20 = b16 * b4;
    const float root = b * (0.726 + 0.812 * b) + 3.7 * b20;
    o.along = root * root * float4(1.0, 0.25, 4.0, 4.0);
    o.about = 0.62665707 * (b * (0.265 + 1.194 * b) + 5.372 * b20 * b2);
    o.within = 2.0 * strandBelow(kStrandPi, o.about) - 1.0;
    o.specular = max(specular, 0.0);
    o.perLog = 1.0 / (5.969 + b * (-0.215 + b * (2.532 + b * (-10.73 + b * (5.574 + b * 0.245)))));
    const float by[4] = { -2.0 * tilt, tilt, 4.0 * tilt, 0.0 };
    [ForceUnroll] for (uint p = 0; p < 4; ++p) o.lean[p] = float2(sin(by[p]), cos(by[p]));
    return o;
}
// What it takes away of each colour on the way inside, to the unit of its radius: `colour`, that of a full head of it, over light's primaries.
float3 strandLoss(Strand s, float3 colour) {
    const float3 root = log(clamp(colour, 0.001, 1.0)) * s.perLog;
    return root * root;
}

// e^-x I0(x), x from 0 (Abramowitz and Stegun 9.8.1 and 9.8.2: within 2e-7).
float strandBessel(float x) {
    if (x < 3.75) {
        const float t = x * x * (1.0 / 14.0625);
        return exp(-x) * (1.0 + t * (3.5156229 + t * (3.0899424 + t * (1.2067492 + t * (0.2659732 + t * (0.0360768 + t * 0.0045813))))));
    }
    const float t = 3.75 / x;
    return rsqrt(x) * (0.39894228 + t * (0.01328592 + t * (0.00225319 + t * (-0.00157565 + t * (0.00916281 + t * (-0.02057706 + t * (0.02635537 + t * (-0.01647633 + t * 0.00392377))))))));
}

// A strand seen from one side: `sine` and `cosine` of the eye's angle from the plane across it, the sine towards its tip.
struct StrandSeen {
    float cosine;
    float4 sines, cosines;  // of that angle, leant for each part
    float4 along;
};
StrandSeen strandSeen(Strand s, float sine) {
    StrandSeen o;
    o.cosine = strandCosine(sine), o.along = s.along;
    [ForceUnroll] for (uint p = 0; p < 4; ++p) {
        o.sines[p] = sine * s.lean[p].y + o.cosine * s.lean[p].x;
        o.cosines[p] = abs(o.cosine * s.lean[p].y - sine * s.lean[p].x);
    }
    return o;
}
// M: how much of each part goes to a light's angle, whose sine is `to`. The integral of each over the sine from -1 to 1 is 1.
float4 strandAlong(StrandSeen e, float to) {
    const float cosine = strandCosine(to);
    float4 o;
    [ForceUnroll] for (uint p = 0; p < 4; ++p) {
        // e^(-sin sin / v) I0(cos cos / v) / (2 v sinh(1 / v)). Its powers are hundreds, and what is left of them, 1 + sin sin -
        // cos cos, is half the square of the way between the light's angle and the lobe's middle: by that nothing cancels.
        const float v = 1.0 / e.along[p], up = to + e.sines[p], aside = cosine - e.cosines[p];
        o[p] = exp(-0.5 * v * (up * up + aside * aside)) * strandBessel(cosine * e.cosines[p] * v) * v / (1.0 - exp(-2.0 * v));
    }
    return o;
}
// N: how much of a part that is brightest at one angle about the strand goes `off` that angle.
float strandAbout(Strand s, float off) {
    off -= 2.0 * kStrandPi * round(off * (0.5 / kStrandPi));
    const float e = exp(-abs(off) / s.about);
    return e / (s.about * (1.0 + e) * (1.0 + e) * s.within);
}

// ---- at one place across it ----------------------------------------------------------------------------------------

// Of light that meets glass from the air at an angle of this cosine, what is thrown back and what goes in: the second by
// itself, as hardly anything does where the light grazes.
float2 strandFresnel(float cosine) {
    const float c = saturate(cosine), t = sqrt(1.0 - (1.0 - c * c) / (kStrandIndex * kStrandIndex));
    const float p = 1.0 / (kStrandIndex * c + t), q = 1.0 / (c + kStrandIndex * t), a = (kStrandIndex * c - t) * p, b = (c - kStrandIndex * t) * q;
    return float2(0.5 * (a * a + b * b), 2.0 * kStrandIndex * c * t * (p * p + q * q));
}
// What goes into each part at `h`, -1 to 1 across the strand by the eye, but for what the inside takes; the angles from the eye
// at which parts 0 to 2 are brightest; and how long the way across the inside is, in radii.
struct StrandAcross {
    float back, on;   // what is thrown back at a wall, and what isn't
    float3 brightest;
    float inside;
};
StrandAcross strandAcross(Strand s, float cosine, float h, float cosineAcross, float in) {  // where h is the sine of the angle `in`
    StrandAcross o;
    const float sine2 = 1.0 - cosine * cosine, index2 = kStrandIndex * kStrandIndex;
    const float bent = h * cosine * rsqrt(index2 - sine2), under = strandAngleInside(bent);
    const float2 wall = strandFresnel(cosine * cosineAcross);
    o.back = min(s.specular * wall.x, 1.0), o.on = max(1.0 - s.specular + s.specular * wall.y, 0.0);
    o.brightest = float3(-2.0 * in, 2.0 * (under - in) + kStrandPi, 4.0 * under - 2.0 * in + 2.0 * kStrandPi);
    o.inside = 2.0 * sqrt((1.0 - bent * bent) / (1.0 - sine2 / index2));
    return o;
}
StrandAcross strandAcross(Strand s, float cosine, float h) { return strandAcross(s, cosine, h, strandCosine(h), strandAngle(h)); }
struct StrandParts { float3 of[4]; };
StrandParts strandParts(StrandAcross a, float3 loss) {
    StrandParts o;
    const float3 through = exp(-loss * a.inside);
    o.of[0] = a.back, o.of[1] = a.on * a.on * through, o.of[2] = o.of[1] * through * a.back;
    o.of[3] = o.of[2] * through * a.back / max(1.0 - through + through * a.on, 1e-30);
    return o;
}
// f |cos| of what its outside throws back and of what went into it, for a light at the sine `to` along the strand and `turned`
// from the eye about it, with the turn that has h = 1 at -90 degrees.
struct StrandSends { float3 outside, inside; };
StrandSends strandSends(Strand s, StrandSeen e, StrandAcross a, StrandParts parts, float to, float turned) {
    const float4 m = strandAlong(e, to);
    StrandSends o;
    o.outside = parts.of[0] * (m[0] * strandAbout(s, turned - a.brightest[0]));
    o.inside = parts.of[1] * (m[1] * strandAbout(s, turned - a.brightest[1])) + parts.of[2] * (m[2] * strandAbout(s, turned - a.brightest[2])) +
               parts.of[3] * (m[3] * (0.5 / kStrandPi));
    return o;
}
// One of the ways that light goes, by three numbers between 0 and 1, and by `of` which of the parts: its sine along the strand
// and its turn from the eye. As thickly as f |cos| of that part over its whole.
void strandTaken(Strand s, StrandSeen e, StrandAcross a, uint p, float3 by, out float to, out float turned) {
    // How far under 1 the cosine to the lobe's middle is: of a narrow lobe that is so little that the cosine itself has lost it.
    const float v = e.along[p], under = clamp(-v * log(by.x + (1.0 - by.x) * exp(-2.0 / v)), 0.0, 2.0);
    to = clamp((under - 1.0) * e.sines[p] + sqrt(under * (2.0 - under)) * cos(2.0 * kStrandPi * by.y) * e.cosines[p], -1.0, 1.0);
    if (p == 3u) { turned = 2.0 * kStrandPi * by.z; return; }
    // Of the logistic's two halves alike: how much lies further out.
    const float beyond = max(strandBelow(-kStrandPi, s.about) + min(by.z, 1.0 - by.z) * s.within, 1e-30), off = min(s.about * log((1.0 - beyond) / beyond), kStrandPi);
    turned = a.brightest[p] + (by.z < 0.5 ? -off : off);
}

// ---- the mean over its width ---------------------------------------------------------------------------------------

// A cell of a look's table: at one angle between eye and light about the strand and one cosine of the eye's along it.
struct StrandCell {
    float3 about;   // N times what goes into parts 0 to 2, the mean over the width, where the inside takes nothing
    float2 inside;  // and by how much of the loss parts 1 and 2 are dimmed: they are times e^(-loss inside)
    float3 rest;    // of part 3, whatever the angle: times rest.x e^(-loss rest.y) (1 - rest.z) / (1 - rest.z e^(-loss rest.y / 3))
};
// The most steps over the half of its width: a rule by middles takes as many as the logistic is narrow. They are closer towards
// the rim, where what is thrown back rises to all of it: with 96 even steps the first part is off by .007 of its peak at a
// roughness of .1, and every part by .1 at the narrowest.
static const uint kStrandSteps = 512u;
StrandCell strandCell(Strand s, float cosine, float turned) {
    StrandCell o = (StrandCell)0;
    float3 all = 0.0;
    float2 dimmed = 0.0;
    float3 rest = 0.0;  // what there is, its length times that, what is thrown back times that
    const uint n = min(uint(4.0 / s.about) + 48u, kStrandSteps);
    [loop] for (uint k = 0; k < n; ++k) {
        const float x = (float(k) + 0.5) / float(n), angle = 0.5 * kStrandPi * x * (1.5 - 0.5 * x * x), w = 0.75 * kStrandPi * (1.0 - x * x) / float(n) * cos(angle);
        const StrandAcross a = strandAcross(s, cosine, sin(angle), cos(angle), angle);
        // The place as far on the other side has the same but for its angles, which are turned the other way.
        const float3 about = 0.5 * w * float3(strandAbout(s, turned - a.brightest[0]) + strandAbout(s, turned + a.brightest[0]), strandAbout(s, turned - a.brightest[1]) + strandAbout(s, turned + a.brightest[1]),
                                              strandAbout(s, turned - a.brightest[2]) + strandAbout(s, turned + a.brightest[2]));
        const float in = a.on * a.on;
        const float3 part = about * float3(a.back, in, in * a.back);
        all += part, dimmed += part.yz * float2(1.0, 2.0) * a.inside;
        rest += w * a.on * a.back * a.back * float3(1.0, 3.0 * a.inside, a.back);
    }
    o.about = all, o.inside = dimmed / max(all.yz, 1e-30);
    o.rest = float3(rest.x, rest.yz / max(rest.x, 1e-30));
    return o;
}
// What the cell sends of each part where the inside takes `loss`: times strandAlong's of that part it is f |cos|, the mean over the width.
StrandParts strandCellParts(StrandCell c, float3 loss) {
    const float3 third = exp(-loss * (c.rest.y / 3.0));
    StrandParts o;
    o.of[0] = c.about.x, o.of[1] = c.about.y * exp(-loss * c.inside.x), o.of[2] = c.about.z * exp(-loss * c.inside.y);
    o.of[3] = (0.5 / kStrandPi) * c.rest.x * third * third * third * (1.0 - c.rest.z) / (1.0 - c.rest.z * third);
    return o;
}
