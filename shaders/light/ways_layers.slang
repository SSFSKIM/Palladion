// ways.slang for a surface with a coat, a sheen or a gloss drawn out one way (layers.slang): the function that the lamps'
// kernels fit, itself. Each layer sends its part of the light along a way; a way on is taken by one of them, about as often
// as light goes there by it. What bounces more than once in a gloss drawn out is an even gloss's of the mean width.
#pragma once
#include "layers.slang"
#include "ways.slang"

// One gloss, which may be drawn out along the first of its axes, and under it the matte part.
struct GlossWays {
    float3x3 axes;
    float3 eye;       // in them
    float2 width;
    float3 f0;
    float f90;
    float3 bounces, matte;  // the matte part over pi
    float under;      // Smith's sum for the eye
};
float smithSum(float2 width, float3 way) {
    const float2 side = way.xy * width;
    return .5 * sqrt(1.0 + dot(side, side) / (way.z * way.z)) - .5;
}
GlossWays glossWays(Scattering s, Lobe lobe) {
    GlossWays o;
    const bool drawn = s.widthAlong > 0.0;
    o.axes = drawn ? float3x3(s.along, cross(s.normal, s.along), s.normal) : axesAbout(s.normal);
    const float3 eye = mul(o.axes, s.toEye);
    o.eye = normalize(float3(eye.xy, max(eye.z, 1e-4)));
    o.width = drawn ? float2(s.widthAlong, s.width) : float2(s.width);
    o.f0 = s.f0, o.f90 = s.f90, o.bounces = lobe.bounces, o.matte = lobe.matte / kLampPi;
    o.under = smithSum(o.width, o.eye);
    return o;
}
// What the gloss sends of the light along `to`, in its axes and above it, and how thickly glossTaken's ways lie there.
float3 glossSends(GlossWays w, float3 to, out float density) {
    const float3 half = normalize(to + w.eye), e = float3(half.xy / w.width, half.z);
    const float d = dot(e, e), seen = 1.0 / (kLampPi * w.width.x * w.width.y * d * d) / (4.0 * w.eye.z);  // D / (4 n.v)
    const float edge = 1.0 - saturate(dot(w.eye, half)), edge2 = edge * edge;
    density = seen / (1.0 + w.under);
    return (w.f0 + (w.f90 - w.f0) * (edge2 * edge2 * edge)) * w.bounces * (seen / (1.0 + w.under + smithSum(w.width, to)));
}
float3 glossTaken(GlossWays w, float2 of) {
    const float turn = 2.0 * kLampPi * of.x;
    const float3 stretched = normalize(float3(w.eye.xy * w.width, w.eye.z));
    const float z = (1.0 - of.y) * (1.0 + stretched.z) - stretched.z, side = sqrt(saturate(1.0 - z * z));
    const float3 c = float3(side * cos(turn), side * sin(turn), z) + stretched;
    const float3 slope = normalize(float3(c.xy * w.width, max(c.z, 1e-9)));
    return 2.0 * dot(w.eye, slope) * slope - w.eye;
}

struct LayerWays {
    GlossWays own, coat;
    Lobe fibres;
    float under, coated;   // what each of the two gets
    float2 taken;          // the shares of the ways taken by the own gloss and by the coat; the others lie as the cosine does
    property float mirrored { get { return taken.x + taken.y; } }
    property float3x3 axes { get { return own.axes; } }
    float widest(float by) { return by < taken.x ? max(own.width.x, own.width.y) : max(coat.width.x, coat.width.y); }  // of what sends the way that `taken` has for it
};
LayerWays waysOf(Over over, Scattering s, Lobe lobe) {
    LayerWays o;
    o.own = glossWays(s, lobe), o.coat = glossWays(over.coat, over.coatLobe), o.fibres = over.fibres;
    o.under = over.under, o.coated = over.coated * over.between;
    const float own = o.under * dot(lobe.reflected * lobe.bounces, float3(1)), even = o.under * dot(max(lobe.matte, 0.0), float3(1)) + dot(o.fibres.reflected, float3(1)),
                coat = o.coated * dot(over.coatLobe.reflected * over.coatLobe.bounces, float3(1));
    const float3 all = float3(own, coat, even), shares = max(all / max(own + coat + even, 1e-9), select(all > 0.0, .1, 0.0));
    o.taken = shares.xy / max(shares.x + shares.y + shares.z, 1e-9);
    return o;
}
Sends sendsAlong(LayerWays w, float3 way) {
    Sends o = { 0.0, 0.0, 0.0 };
    const float3 to = mul(w.own.axes, way), over = mul(w.coat.axes, way);
    float density;
    if (to.z > 0.0) {
        o.mirrored = glossSends(w.own, to, density) * w.under, o.matte = w.own.matte * (to.z * w.under);
        o.density = density * w.taken.x + (1.0 - w.taken.x - w.taken.y) * to.z / kLampPi;
        if (any(w.fibres.reflected > 0.0)) o.mirrored += w.fibres.reflected * sheenAt(w.fibres, way, to.z);
    }
    if (w.coated > 0.0 && over.z > 0.0) o.mirrored += glossSends(w.coat, over, density) * w.coated, o.density += density * w.taken.y;
    return o;
}
bool taken(LayerWays w, float3 of, out float3 way) {
    if (of.z < w.taken.x + w.taken.y) {
        const bool own = of.z < w.taken.x;
        const float3 to = own ? glossTaken(w.own, of.xy) : glossTaken(w.coat, of.xy);
        way = normalize(mul(to, own ? w.own.axes : w.coat.axes));
        return to.z > 0.0;
    }
    const float turn = 2.0 * kLampPi * of.x, r = sqrt(of.y);
    const float3 to = float3(r * cos(turn), r * sin(turn), sqrt(max(1.0 - of.y, 0.0)));
    way = normalize(mul(to, w.own.axes));
    return to.z > 0.0;
}
