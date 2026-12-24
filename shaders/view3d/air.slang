// Light and mist in the air (scene::Density), asked by whatever is seen through it. A surface at depth s, seen through the
// air before it, sends D(s) times its light and its opacity times C(s), where C(s) is the light that the air sends from the
// eye up to s and D(s) what it lets through; its opacity stays as it is. Done to each surface of a pixel, the solid one
// included, that is exact for any stack of them in any order, since what lies between two of them cancels out. So nothing
// of the air has a place in the order of the surfaces, and none of their walks knows of it.
//
// The records come from air.cpp: a head, the layers, a row for each layer and moment, and for each tile a bit for each layer.
#pragma once
struct AirHead {
    uint layers, covering;  // those that cover come first
    uint across;            // tiles in a row
    uint moments;
    float2 scale, first;    // a pixel's middle to -1..1 over the picture, y up
    float2 depth;           // the raster's depth at a distance d along the view: x + y / d, or x + y * d
    float2 half_;           // the picture's half sides at distance 1
    uint perspective;
    uint kinds;             // of the draws' records, two that stand for the air alone: of scene light, and of light as it is shown
    uint pad[2];
};
struct AirLayer {
    float3 colour;
    uint kind;      // and AIR_* above it
    float gain;     // from the sum over its shape to what it adds, or to its optical depth
    float a, b, pad;
};
// A line of sight in the layer's own space, as a function of the distance s along the view:
// (p + side) + (s - at) (d + side / at), side = q.x px + q.y py.
struct AirRow {
    float3 p; float at;
    float3 px; float inv;  // 1 / at; 0 where the lines of sight are parallel
    float3 py; float pad0;
    float3 d; float pad1;
};
static const uint AIR_TILE = 16u, AIR_KIND = 255u, AIR_COVERS = 1u << 8, AIR_SHOWN = 1u << 9;
static const uint AIR_BALL = 0u, AIR_HALO = 1u, AIR_HAZE = 2u;
// The most layers that cover which a pixel takes; more of them than that are left out.
#ifndef AIR_MOST
#define AIR_MOST 8
#endif

// What lies in the air up to some depth.
struct Air {
    float3 light;      // C: scene light that it sends,
    float weight;      // and how much of the pixel that light has
    float3 shown;      // C: light as it is shown
    float left;        // D: of scene light
    float3 leftShown;  // D: of light as it is shown
    float leftWeight;  // D: of a scene light's part of the pixel
};
Air noAir() {
    Air a;
    a.light = float3(0), a.weight = 0.0, a.shown = float3(0), a.left = 1.0, a.leftShown = float3(1), a.leftWeight = 1.0;
    return a;
}
// A surface's shown light, scene light and the latter's part of the pixel, all times its opacity, seen through it.
void through(Air a, float opacity, inout float3 shown, inout float3 light, inout float weight) {
    shown = a.leftShown * shown + opacity * a.shown;
    light = a.left * light + opacity * a.light;
    weight = a.leftWeight * weight + opacity * a.weight;
}

// A see-through surface's straight colour seen through it, where a fragment holds light of one kind: its own, and how much
// of its opacity is left to it; and what the air shows of the other kind, a fragment of its own right behind, with its
// opacity where the surface's is `opacity`.
struct AirFragment {
    float3 colour, other;
    float share, opacity;
};
AirFragment throughFragment(Air a, float3 colour, bool display, float opacity) {
    AirFragment o;
    const float mine = display ? 1.0 - a.weight : a.weight + a.leftWeight, theirs = 1.0 - mine;
    o.share = mine;
    o.colour = (display ? a.leftShown * colour + a.shown : a.left * colour + a.light) / max(mine, 1e-6);
    o.other = (display ? a.light : a.shown) / max(theirs, 1e-6);
    o.opacity = theirs * 2047.0 < 0.5 ? 0.0 : opacity * theirs / max(1.0 - opacity * mine, 1e-6);
    return o;
}

float airDistance(AirHead* air, float z) { return air->perspective != 0u ? air->depth.y / (z - air->depth.x) : (z - air->depth.x) / air->depth.y; }

// One layer on one line of sight: its sum from anywhere up to s is run(s), but for a constant.
struct AirRun {
    uint kind;
    float mid, k;  // a Ball's or a Halo's nearest point to its middle, and its own units in one of s; a Haze's height at s = 0, and its climb
    float h2, h;   // the half chord
    float p, w;    // of a Halo
    float gain;
    float run(float s) {
        if (kind == AIR_HAZE) {
            if (w == 0.0) return gain * s * p;
            const float z = mid + k * s;
            return gain * (z < 0.0 ? z : 1.0 - exp(-z)) * p;
        }
        const float u = clamp(k * (s - mid), -h, h);
        if (kind == AIR_HALO) return gain * (atan(u / p) / p - u * w);
        const float v = u * u;
        return gain * u * (h2 * h2 + v * (v * 0.2 - h2 * (2.0 / 3.0)));
    }
    // Where it has run to `amount` since s0, which lies before.
    float reach(float s0, float amount) {
        if (kind == AIR_HAZE) {
            if (w == 0.0) return s0 + amount / max(gain * p, 1e-20);
            const float v = (run(s0) + amount) / (gain * p);
            return ((v < 0.0 ? v : -log(max(1.0 - v, 1e-12))) - mid) / k;
        }
        // Along its chord every ball's sum is one curve, whose inverse this is within 0.0026. A halo borrows it.
        const float low = run(mid - h / k), y = saturate((run(s0) + amount - low) / max(-2.0 * low, 1e-20));
        const float c = pow(max(min(y, 1.0 - y), 1e-9), 1.0 / 3.0);
        const float t = c * (0.48488733 + c * (c * 0.24898433 - 0.01885822));
        return mid + (y < 0.5 ? 2.0 * t - 1.0 : 1.0 - 2.0 * t) * h / k;
    }
};
// False where the line of sight misses it. `end`: how far one looks.
bool airRun(AirLayer l, AirRow r, float2 q, float far, float2 half_, out AirRun o) {
    const float3 side = r.px * q.x + r.py * q.y, p = r.p + side, d = r.d + side * r.inv;
    o.kind = l.kind & AIR_KIND, o.gain = l.gain;
    o.h2 = 0.0, o.h = 0.0, o.w = 0.0, o.p = 1.0;
    if (o.kind == AIR_HAZE) {
        // Depth is measured along the view, mist along the line.
        const float longer = r.inv != 0.0 ? sqrt(1.0 + dot(q * half_, q * half_)) : 1.0;
        o.mid = p.z - r.at * d.z, o.k = d.z;
        o.p = longer;
        if (l.a <= 0.0) return true;
        if (abs(o.k * far) < 1e-2) o.p = longer * exp(-max(o.mid + 0.5 * o.k * far, 0.0));
        else o.w = 1.0, o.p = longer / o.k;
        return true;
    }
    const float a = dot(d, d), t = -dot(p, d) / a;
    const float3 near = p + t * d;
    o.h2 = 1.0 - dot(near, near);
    if (o.h2 <= 0.0) return false;
    o.k = sqrt(a), o.mid = r.at + t, o.h = sqrt(o.h2);
    if (o.kind == AIR_HALO) {
        const float rim = 1.0 + l.a * l.a;
        o.p = sqrt(rim - o.h2), o.w = 1.0 / rim;
    }
    return true;
}

// The air at a pixel, up to the distance s along the view.
Air airTo(AirHead* air, uint2 pixel, float s, uint moment = 0u) {
    Air o = noAir();
    const uint layers = air->layers, moments = air->moments, words = (layers + 31u) / 32u;
    AirLayer* layer = (AirLayer*)(air + 1);
    AirRow* row = (AirRow*)(layer + layers);
    uint* bits = (uint*)(row + layers * moments) + words * (pixel.y / AIR_TILE * air->across + pixel.x / AIR_TILE);
    const float2 q = (float2(pixel) + 0.5) * air->scale + air->first, half_ = air->half_;

    AirRun covers[AIR_MOST];
    float thick[AIR_MOST], start[AIR_MOST];  // the optical depth of each up to s, and its run at the eye
    float3 colour[AIR_MOST];
    uint shown = 0u, n = 0u;
    float all = 0.0;
    float3 adds = float3(0), hides = float3(1);
    [ForceUnroll] for (uint i = 0; i < AIR_MOST; ++i) thick[i] = 0.0, start[i] = 0.0, colour[i] = float3(0);
    for (uint w = 0; w < words; ++w)
        for (uint left = bits[w]; left != 0u; left &= left - 1u) {
            const uint k = 32u * w + firstbitlow(left);
            const AirLayer l = layer[k];
            AirRun r;
            if (!airRun(l, row[k * moments + moment], q, s, half_, r)) continue;
            const float from = r.run(0.0), amount = r.run(s) - from;
            if (!(amount > 0.0)) continue;
            if ((l.kind & AIR_COVERS) != 0u) {
                if (n == AIR_MOST) continue;
                [ForceUnroll] for (uint i = 0; i < AIR_MOST; ++i)
                    if (i == n) covers[i] = r, thick[i] = min(amount, 80.0), start[i] = from, colour[i] = l.colour;
                if ((l.kind & AIR_SHOWN) != 0u) shown |= 1u << n;
                all += min(amount, 80.0), ++n;
                continue;
            }
            // Light: dimmed by what covers before it, asked at two places of what is seen of it.
            float seen = 1.0;
            if (n != 0u) {
                float2 before = float2(0);
                const float2 at = float2(r.reach(0.0, 0.2113249 * amount), r.reach(0.0, 0.7886751 * amount));
                [ForceUnroll] for (uint i = 0; i < AIR_MOST; ++i)
                    if (i < n) before += clamp(float2(covers[i].run(at.x), covers[i].run(at.y)) - start[i], 0.0, thick[i]);
                seen = 0.5 * (exp(-before.x) + exp(-before.y));
            }
            const float3 more = amount * seen * l.colour;
            if ((l.kind & AIR_SHOWN) != 0u) hides *= 1.0 - saturate(more);
            else adds += more;
        }
    if (n != 0u) {
        // What covers: each asks the others the same, and together they take exactly what all of them take.
        const float through = exp(-all);
        float sum = 0.0;
        float3 light = float3(0), plain = float3(0);
        float lit = 0.0;
        [ForceUnroll] for (uint i = 0; i < AIR_MOST; ++i) {
            if (i >= n) break;
            const float gone = 1.0 - exp(-thick[i]);
            float share = gone;
            if (n != 1u) {
                const float2 at = float2(covers[i].reach(0.0, -log(1.0 - 0.2113249 * gone)), covers[i].reach(0.0, -log(1.0 - 0.7886751 * gone)));
                float2 before = float2(0);
                [ForceUnroll] for (uint j = 0; j < AIR_MOST; ++j)
                    if (j < n && j != i) before += clamp(float2(covers[j].run(at.x), covers[j].run(at.y)) - start[j], 0.0, thick[j]);
                share *= 0.5 * (exp(-before.x) + exp(-before.y));
            }
            sum += share;
            if ((shown >> i & 1u) != 0u) plain += share * colour[i];
            else light += share * colour[i], lit += share;
        }
        const float right = (1.0 - through) / max(sum, 1e-20);
        o.light = right * light, o.weight = right * lit, o.shown = right * plain;
        o.left = through, o.leftShown = float3(through), o.leftWeight = through;
    }
    // Light adds to scene light and dims none of it. Over what is shown as it is, it takes as much of the pixel as it is
    // bright; light that is itself shown lies over it as `screen` does.
    if (any(adds > 0.0)) {
        const float rest = exp(-max(adds.x, max(adds.y, adds.z)));
        o.light += adds;
        o.weight = 1.0 - (1.0 - o.weight) * rest;
        o.shown *= rest, o.leftShown *= rest, o.leftWeight *= rest;
    }
    if (any(hides < 1.0)) {
        const float rest = min(hides.x, min(hides.y, hides.z));
        o.shown = 1.0 - (1.0 - o.shown) * hides, o.leftShown *= hides;
        o.light *= rest, o.weight *= rest, o.left *= rest, o.leftWeight *= rest;
    }
    return o;
}
