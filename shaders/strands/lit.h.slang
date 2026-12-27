// What a strand sends to the eye at a place of it, the mean over its width, from what its body's cells hold for this frame (frame.h.slang).
#pragma once
#include "lamp.h.slang"

// Light that has come round lies on a cone about a strand: how much, its middle along the strand and how far it is spread there, and from which side.
struct Held { float3 much, side; float middle, spread; };
Held heldAt(float4 light, float4 way, float3 t) {
    const float square = clamp(way.w, 0.0, 1.0);
    Held o;
    o.much = light.rgb;
    o.middle = clamp(dot(way.xyz, t), -0.98, 0.98);
    o.spread = clamp(square - o.middle * o.middle, 0.0, 0.3333);
    o.side = (way.xyz - t * dot(way.xyz, t)) * rsqrt(max(1.0 - square, 0.02));
    return o;
}
// A strand as it is seen from somewhere, all in the rows' space.
struct StrandPlace {
    float3 t, e, b;          // the way to its tip; across it, towards the eye; and the third
    float3 loss;
    Strand look;
    StrandSeen seen;
    Turns row;
    float4 lets, cells;      // PointNear's
};
StrandPlace strandPlace(BodyOf c, Strand look, float3 t, float3 toEye, float3 colour, PointNear near) {
    StrandPlace o;
    const float up = dot(toEye, t);
    float3 e = toEye - t * up;
    const float s = dot(e, e);
    if (s < 1e-8) e = axesOf(t)[0];
    else e *= rsqrt(s);
    o.t = t, o.e = e, o.b = cross(t, e);
    o.loss = strandLoss(look, colour), o.look = look;
    o.seen = strandSeen(look, up), o.row = rowAt(c, o.seen.cosine);
    o.lets = unpackNear(near.lets), o.cells = unpackNear(near.cells);
    return o;
}
// Strands near this one send their light from where they are and not from where the cells have them: by as much more or less of it comes from a way.
float moreNear(StrandPlace p, float3 d) { return min((1.0 - nearLets(p.lets, d)) / max(1.0 - nearLets(p.cells, d), 0.02), 3.0); }

// Of a lamp, by itself. `arrives`: what of it comes from beyond what is near. `uneven` gathers, where `wide` asks for it, how the light lies over the strand's width
// from -b to b: how much of it, that times the mean of the place there, and times the mean of (3 place place - 1) / 2.
float3 lampLit(BodyOf c, StrandPlace p, LampSeen s, float4 own[3], bool casts, float arrives, bool wide, inout float3 uneven) {
    const float3 straight = turned3(own, s.way);
    const float one = rsqrt(max(dot(straight, straight), 1e-30));
    const float3 to = straight * one, x = turned3(own, s.x) * one, y = turned3(own, s.y) * one, round = cross(p.t, to);
    const float up = dot(to, p.t), c2 = max(1.0 - up * up, 1e-4);
    const float along2 = (dot(x, p.t) * dot(x, p.t) + dot(y, p.t) * dot(y, p.t)) * s.round, about2 = (dot(x, round) * dot(x, round) + dot(y, round) * dot(y, round)) * s.round / (c2 * c2);
    StrandSeen wider = p.seen;
    wider.along += along2;
    const float turned = atan2(dot(to, p.b), dot(to, p.e));
    const LookCell w = lookAt(c, p.seen.cosine, abs(turned), sqrt(about2));
    const float4 m = strandAlong(wider, up);
    const float3 once = w.w1 * m.y * exp(-p.loss * w.m1), two = w.w2 * m.z * exp(-p.loss * w.m2), light = s.light * arrives * (casts ? nearLets(p.lets, to) : 1.0);
    if (wide) {
        float3 side, rim;
        sidesAt(c, p.seen.cosine, abs(turned), side, rim);
        const float3 much = float3(skyLuma(light) * w.w0 * m.x, skyLuma(light * once), skyLuma(light * two));
        uneven += float3(0.0, turned < 0.0 ? dot(much, side) : -dot(much, side), dot(much, rim));
    }
    return (w.w0 * m.x + once + two + restOf(p.row.rest, p.loss) * m.w / (2.0 * kStrandPi)) * light;
}
// Of a lamp's light that has come round.
float3 roundLit(StrandPlace p, float4 light, float4 way) {
    Held h = heldAt(light, way, p.t);
    const float q = sqrt(1.0 - h.middle * h.middle), sure = min(length(h.side), 1.0), s2 = sure * sure;
    const float3 to = h.side / max(sure, 1e-6);
    float whole = 0.0;
    float3 mean = 0.0;
    static const float2 six[6] = { float2(1, 0), float2(0.5, 0.8660254), float2(-0.5, 0.8660254), float2(-1, 0), float2(-0.5, -0.8660254), float2(0.5, -0.8660254) };
    [ForceUnroll] for (uint k = 0; k < 6u; ++k) {
        const float3 d = p.e * six[k].x + p.b * six[k].y;
        const float x = dot(d, to), two = 2.0 * x * x - 1.0;
        const float a = max(1.0 + 2.0 * sure * x + 2.0 * s2 * s2 * two + 2.0 * s2 * s2 * s2 * s2 * sure * x * (2.0 * two - 1.0), 0.0) / 6.0 * moreNear(p, d * q + p.t * h.middle);
        whole += a, mean += d * a;
    }
    h.much *= whole, h.side = mean / max(whole, 1e-6);
    const Parts4 parts = partsOf(p.row, p.loss, p.e, h.side);
    StrandSeen wider = p.seen;
    wider.along += min(uncut(h.spread), 30.0);
    const float4 m = strandAlong(wider, h.middle);
    float3 sum = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) sum += parts.of[k] * m[k];
    return sum * h.much / (2.0 * kStrandPi);
}
// Of what comes from all sides: what has come round, and what is let through by what is near of that which comes by itself.
float3 skyLit(StrandPlace p, float3 light, float3 way, float3 far, float3 farWay) {
    const float3 six[3] = { p.t, p.e, p.b };
    float round = 0.0, first = 0.0;
    float3 roundWay = 0.0, firstWay = 0.0;
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) {
        const float2 r = max(1.0 + float2(3.0, -3.0) * dot(way, six[k]), 0.0) * float2(moreNear(p, six[k]), moreNear(p, -six[k])) / 6.0;
        const float2 f = max(1.0 + float2(3.0, -3.0) * dot(farWay, six[k]), 0.0) * float2(nearLets(p.lets, six[k]), nearLets(p.lets, -six[k])) / 6.0;
        round += r.x + r.y, roundWay += six[k] * (r.x - r.y), first += f.x + f.y, firstWay += six[k] * (f.x - f.y);
    }
    const float3 a = light * round, b = far * first, most = a + b;
    const float3 mean = (roundWay / max(round, 1e-6) * skyLuma(a) + firstWay / max(first, 1e-9) * skyLuma(b)) / max(skyLuma(most), 1e-9);
    // Even light, with a side and an end: over the lobes by their means of the sine and the cosine.
    const Parts4 all = partsOf(p.row, p.loss, 0.0, 0.0), turn = partsOf(p.row, p.loss, 1.0, 0.3);
    float3 sum = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        const float over = 1.0 / p.look.along[k], much = 1.0 / tanh(min(over, 40.0)) - p.look.along[k];  // Langevin: how far a lobe's middle is out
        sum += max(all.of[k] * (1.0 - 3.0 * dot(mean, p.t) * p.seen.sines[k] * much) + (turn.of[k] - all.of[k]) * (5.0 * dot(mean, p.e) * p.seen.cosines[k] * much), 0.0);
    }
    return sum * most / (4.0 * kStrandPi);
}
