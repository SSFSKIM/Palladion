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
//   nearly one length at each angle that the colour can be left out of the table (kStrandWays: off by .0003 of the lobe's peak
//   for the light that goes through, by .003 for the second glint).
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
float strandPower(float x, uint n) {
    float o = 1.0;
    for (; n != 0u; n >>= 1, x *= x) if ((n & 1u) != 0u) o *= x;
    return o;
}
Strand strandOf(float roughness, float tilt, float specular) {
    Strand o;
    const float b = clamp(roughness, 0.04472136, 1.0), root = b * (0.726 + 0.812 * b) + 3.7 * strandPower(b, 20u);
    o.along = root * root * float4(1.0, 0.25, 4.0, 4.0);
    o.about = 0.62665707 * (b * (0.265 + 1.194 * b) + 5.372 * strandPower(b, 22u));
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
    o.cosine = sqrt(max(1.0 - sine * sine, 0.0)), o.along = s.along;
    [ForceUnroll] for (uint p = 0; p < 4; ++p) {
        o.sines[p] = sine * s.lean[p].y + o.cosine * s.lean[p].x;
        o.cosines[p] = abs(o.cosine * s.lean[p].y - sine * s.lean[p].x);
    }
    return o;
}
// M: how much of each part goes to a light's angle, whose sine is `to`. The integral of each over the sine from -1 to 1 is 1.
float4 strandAlong(StrandSeen e, float to) {
    const float cosine = sqrt(max(1.0 - to * to, 0.0));
    float4 o;
    [ForceUnroll] for (uint p = 0; p < 4; ++p) {
        const float v = 1.0 / e.along[p], a = cosine * e.cosines[p] * v;
        // e^(-sin sin / v) I0(cos cos / v) / (2 v sinh(1 / v)), its large powers taken together.
        o[p] = exp(a - (to * e.sines[p] + 1.0) * v) * strandBessel(a) * v / (1.0 - exp(-2.0 * v));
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

// Of light that meets glass from the air at an angle of this cosine, what is thrown back.
float strandFresnel(float cosine) {
    const float c = saturate(cosine), t = sqrt(1.0 - (1.0 - c * c) / (kStrandIndex * kStrandIndex));
    const float a = (kStrandIndex * c - t) / (kStrandIndex * c + t), b = (c - kStrandIndex * t) / (c + kStrandIndex * t);
    return 0.5 * (a * a + b * b);
}
// What goes into each part at `h`, -1 to 1 across the strand by the eye, but for what the inside takes; the angles from the eye
// at which parts 0 to 2 are brightest; and how long the way across the inside is, in radii.
struct StrandAcross {
    float back;       // what is thrown back at a wall
    float3 brightest;
    float inside;
};
StrandAcross strandAcross(Strand s, float cosine, float h) {
    StrandAcross o;
    const float sine2 = 1.0 - cosine * cosine, index2 = kStrandIndex * kStrandIndex;
    const float bent = h * cosine * rsqrt(index2 - sine2), in = asin(clamp(h, -1.0, 1.0)), under = asin(bent);
    o.back = min(s.specular * strandFresnel(cosine * sqrt(max(1.0 - h * h, 0.0))), 1.0);
    o.brightest = float3(-2.0 * in, 2.0 * (under - in) + kStrandPi, 4.0 * under - 2.0 * in + 2.0 * kStrandPi);
    o.inside = 2.0 * sqrt((1.0 - bent * bent) / (1.0 - sine2 / index2));
    return o;
}
struct StrandParts { float3 of[4]; };
StrandParts strandParts(StrandAcross a, float3 loss) {
    StrandParts o;
    const float3 through = exp(-loss * a.inside);
    const float in = (1.0 - a.back) * (1.0 - a.back);
    o.of[0] = a.back, o.of[1] = in * through, o.of[2] = o.of[1] * through * a.back;
    o.of[3] = a.back < 1.0 ? o.of[2] * through * a.back / max(1.0 - through * a.back, 1e-6) : 0.0;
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
    const float v = e.along[p], cosine = clamp(1.0 + v * log(by.x + (1.0 - by.x) * exp(-2.0 / v)), -1.0, 1.0), sine = sqrt(1.0 - cosine * cosine);
    to = clamp(-cosine * e.sines[p] + sine * cos(2.0 * kStrandPi * by.y) * e.cosines[p], -1.0, 1.0);
    if (p == 3u) { turned = 2.0 * kStrandPi * by.z; return; }
    const float low = strandBelow(-kStrandPi, s.about), u = clamp(low + by.z * s.within, 1e-7, 1.0 - 1e-7);
    turned = a.brightest[p] + clamp(-s.about * log(1.0 / u - 1.0), -kStrandPi, kStrandPi);
}

// ---- the mean over its width ---------------------------------------------------------------------------------------

// A cell of a look's table: at one angle between eye and light about the strand and one cosine of the eye's along it.
struct StrandCell {
    float3 about;   // N times what goes into parts 0 to 2, the mean over the width, where the inside takes nothing
    float2 inside;  // and by how much of the loss parts 1 and 2 are dimmed: they are times e^(-loss inside)
    float3 rest;    // of part 3, whatever the angle: times rest.x e^(-loss rest.y) (1 - rest.z) / (1 - rest.z e^(-loss rest.y / 3))
};
static const uint kStrandSteps = 96u;  // of the half of its width; an even number of places of a rule by middles, thicker towards the rim
StrandCell strandCell(Strand s, float cosine, float turned) {
    StrandCell o = (StrandCell)0;
    float3 all = 0.0;
    float2 dimmed = 0.0;
    float3 rest = 0.0;  // what there is, its length times that, what is thrown back times that
    const uint n = 2u * kStrandSteps;
    [loop] for (uint k = 0; k < n; ++k) {
        const float angle = kStrandPi * ((float(k) + 0.5) / float(n) - 0.5), h = sin(angle), w = 0.5 * cos(angle) * kStrandPi / float(n);
        const StrandAcross a = strandAcross(s, cosine, h);
        const float in = w * (1.0 - a.back) * (1.0 - a.back), third = in * a.back * a.back / max(1.0 - a.back, 1e-6);
        const float3 part = float3(w * a.back * strandAbout(s, turned - a.brightest[0]), in * strandAbout(s, turned - a.brightest[1]), in * a.back * strandAbout(s, turned - a.brightest[2]));
        all += part, dimmed += part.yz * float2(1.0, 2.0) * a.inside;
        rest += third * float3(1.0, 3.0 * a.inside, a.back);
    }
    o.about = all, o.inside = dimmed / max(all.yz, 1e-30);
    o.rest = float3(rest.x, rest.yz / max(rest.x, 1e-30));
    return o;
}
