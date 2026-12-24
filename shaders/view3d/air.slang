// Light and mist in the air (scene::Density), asked by whatever is seen through it. A surface at depth s, seen through the
// air before it, sends D(s) times its light and its opacity times C(s), where C(s) is the light that the air sends from the
// eye up to s and D(s) what it lets through; its opacity stays as it is. Done to each surface of a pixel, the solid one
// included, that is exact for any stack of them in any order, since what lies between two of them cancels out. So nothing
// of the air has a place in the order of the surfaces, and none of their walks knows of it.
//
// The records come from air.cpp: a head, the layers, a row for each layer and moment, and for each tile a bit for each
// layer. For a whole shutter (AIR_MOMENTS) a word for each tile follows: how much
// what lies there changes (airPace).
#pragma once
#include "developed.slang"
struct AirHead {
    uint layers, covering;  // those that cover come first
    uint across;            // tiles in a row
    uint moments;
    float2 scale, first;    // a pixel's middle to -1..1 over the picture, y up
    float2 depth;           // the raster's depth at a distance d along the view: x + y / d, or x + y * d
    float2 half_;           // the picture's half sides at distance 1
    uint perspective;
    uint kinds;             // of the draws' records, two that stand for the air alone: of scene light, and of light as it is shown
    uint down;              // rows of tiles
    uint look;              // developed.slang's, by which scene light is developed with a bare background; 0: by none
    float3 behind; float pad0;     // the light that it develops to the background, or to the nearest that it can,
    float3 shownBehind; float pad1; // and what it makes of that
};
struct AirLayer {
    float3 colour;
    uint kind;      // and AIR_* above it
    float gain;     // from the sum over its shape to what it adds, or to its optical depth
    float a, b;
    float start;    // of a Cone and a Shaft, the share of its length along which it begins, half of that before it: a pixel or two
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
static const uint AIR_BALL = 0u, AIR_HALO = 1u, AIR_HAZE = 2u, AIR_CONE = 3u, AIR_SHAFT = 4u;  // from the cone on: light alone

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

float airDistance(AirHead* air, float z) {
    z = z > 0.0 ? min(z, 1.0) : 0.0;  // a sliver's edge can have a depth that is no number
    return air->perspective != 0u ? air->depth.y / (z - air->depth.x) : (z - air->depth.x) / air->depth.y;
}

// A row at the time t of the shutter, whose moments stand in the middle of its equal parts: linear between two of them, and
// before the first and past the last.
AirRow airRow(AirRow* rows, uint moments, float t) {
#ifdef AIR_MOMENTS
    if (moments > 1u) {
        const float x = t * float(moments) - 0.5, low = clamp(floor(x), 0.0, float(moments) - 2.0), f = x - low;
        AirRow a = rows[uint(low)];
        const AirRow b = rows[uint(low) + 1u];
        a.p = lerp(a.p, b.p, f), a.px = lerp(a.px, b.px, f), a.py = lerp(a.py, b.py, f), a.d = lerp(a.d, b.d, f);
        return a;
    }
#endif
    return rows[0];
}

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
        // A Ball is (1 - r^2)^2, and a Halo 1 / (r^2 + a^2) times ((1 - r^2) / (1 + a^2))^3, which is what is left of the
        // first of these when three terms of its series about the rim are taken off: so it has no edge there to see.
        const float v = u * u, ball = u * (h2 * h2 + v * (v * 0.2 - h2 * (2.0 / 3.0)));
        if (kind == AIR_HALO) return gain * (atan(u / p) / p - w * (u + w * (u * (h2 - v * (1.0 / 3.0)) + w * ball)));
        return gain * ball;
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

// Light that has an outline and goes one way, on its own axis from 0 to 1, and softly to nothing there: a lamp's cone and a
// window's shaft. No formula has where such a sum has got to; but over any stretch of a line of sight a few places give it
// (Gauss), and the same places say where its light lies: two, as far to each side of the middle as it is spread, stand for
// it where it asks how much mist lies before it.
struct AirLight {
    float amount;
    float2 at;  // along the view
};
static const float4 kAirPlaces = float4(0.0694318442, 0.3300094782, 0.6699905218, 0.9305681558), kAirShares = float4(0.1739274226, 0.3260725774, 0.3260725774, 0.1739274226);
void airWithin(float p, float d, float lo, float hi, inout float a, inout float b) {  // the part of a..b where p + d t is
    d = abs(d) < 1e-7 ? 1e-7 : d;
    const float x = (lo - p) / d, y = (hi - p) / d;
    a = max(a, min(x, y)), b = min(b, max(x, y));
}
float airFade(float z, float start) { const float v = saturate(1.0 - z * z), u = saturate(z / start + 0.5); return v * v * v * (u * u * (3.0 - 2.0 * u)); }
float airSide(float x, float soft) { return smoothstep(0.0, 1.0, saturate((1.0 - abs(x)) / soft)); }
bool airLight(AirLayer l, AirRow r, float2 q, float s, out AirLight o) {
    const float3 side = r.px * q.x + r.py * q.y, p = r.p + side, d = r.d + side * r.inv;
    const bool cone = (l.kind & AIR_KIND) == AIR_CONE;
    float a = -r.at, b = s - r.at;  // from the eye to there, counted from the row's own distance
    o.amount = 0.0, o.at = float2(0);
    airWithin(p.z, d.z, -0.5 * l.start, 1.0, a, b);
    float4 at, much;  // of the light in up to three stretches: how much, times where, and times where squared
    float all = 0.0, where = 0.0, spread = 0.0;
    if (cone) {
        // Its radius is l.a at the lamp and 1 at its end, and its light falls as the square of that. Along one over the
        // radius that is a polynomial, so the places stand evenly in perspective.
        const float grows = 1.0 - l.a, rp = l.a + grows * p.z, rd = grows * d.z;
        float A = dot(d.xy, d.xy) - rd * rd;
        const float B = dot(p.xy, d.xy) - rp * rd, C = dot(p.xy, p.xy) - rp * rp, D = B * B - A * C;
        A = abs(A) < 1e-9 ? 1e-9 : A;
        if (D > 0.0) {
            const float u = -(B + (B < 0.0 ? -1.0 : 1.0) * sqrt(D)), x = u / A, y = C / (abs(u) < 1e-20 ? 1e-20 : u);
            const float lo = min(x, y), hi = max(x, y);
            if (A > 0.0) a = max(a, lo), b = min(b, hi);
            else if (rd > 0.0) a = max(a, hi);
            else b = min(b, lo);
        } else if (A > 0.0) return false;
        if (!(a < b)) return false;
        const float ra = max(rp + rd * a, 1e-6), rb = max(rp + rd * b, 1e-6);
        const float4 even = rb + (ra - rb) * kAirPlaces;
        at = a + (b - a) * kAirPlaces * ra / even;
        [ForceUnroll] for (uint i = 0; i < 4; ++i) {
            const float2 v = (p.xy + d.xy * at[i]) * even[i] / (ra * rb);
            const float open = saturate(1.0 - dot(v, v));
            much[i] = kAirShares[i] * open * open * airFade(p.z + d.z * at[i], l.start);
        }
        much *= (b - a) / (ra * rb);
        all = dot(much, float4(1)), where = dot(much, at), spread = dot(much, at * at);
    } else {
        airWithin(p.x, d.x, -1.0, 1.0, a, b), airWithin(p.y, d.y, -1.0, 1.0, a, b);
        if (!(a < b)) return false;
        // Up one side, level, and down the other. Where it is nowhere level, up and down meet where it is thickest, about.
        float from = a, to = b;
        airWithin(p.x, d.x, l.a - 1.0, 1.0 - l.a, from, to), airWithin(p.y, d.y, l.b - 1.0, 1.0 - l.b, from, to);
        if (!(from < to)) from = to = clamp(-dot(p.xy, d.xy) / max(dot(d.xy, d.xy), 1e-20), a, b);
        const float ends[4] = {a, from, to, b};
        [ForceUnroll] for (uint k = 0; k < 3; ++k) {
            const float long = ends[k + 1] - ends[k];
            at = ends[k] + long * kAirPlaces;
            [ForceUnroll] for (uint i = 0; i < 4; ++i) {
                const float3 v = p + d * at[i];
                much[i] = kAirShares[i] * long * airSide(v.x, l.a) * airSide(v.y, l.b) * airFade(v.z, l.start);
            }
            all += dot(much, float4(1)), where += dot(much, at), spread += dot(much, at * at);
        }
    }
    if (!(all > 0.0)) return false;
    const float middle = where / all, away = sqrt(max(spread / all - middle * middle, 0.0));
    o.amount = l.gain * length(d) * all, o.at = r.at + float2(middle - away, middle + away);
    return true;
}

uint airWords(AirHead* air) { return (air->layers + 31u) / 32u; }
uint airTile(AirHead* air, float2 place) {
    const uint2 at = min(uint2(max(place, 0.0)) / AIR_TILE, uint2(air->across, air->down) - 1u);
    return at.y * air->across + at.x;
}
uint* airBits(AirHead* air) { return (uint*)((AirRow*)((AirLayer*)(air + 1) + air->layers) + air->layers * air->moments); }

// What lies there in all.
struct AirSum {
    float3 light; float weight;  // of what covers: the scene light that it sends, and how much of the pixel that has;
    float3 plain; float left;    // the light as it is shown, and what is left of what lies behind
    float3 adds;                 // of light alone: scene light,
    float3 hides;                // and, as it is shown, one less it
};
// Of what covers, 32 of them from 32 v on, those that lie in a tile, but for layer k.
uint airOthers(uint* bits, uint covering, uint v, uint k) {
    uint o = bits[v];
    if (32u * (v + 1u) > covering) o &= (1u << (covering & 31u)) - 1u;
    if (v == k / 32u) o &= ~(1u << (k & 31u));
    return o;
}
// The air at a place of the picture, in px, up to the distance s along the view. Each layer there asks, at two places of
// what is seen of it, how much of what covers lies before it; together those that cover take exactly what all of them
// take. Nothing is kept from one to the next, so any number may lie in a tile.
AirSum airSum(AirHead* air, float2 place, float s, float t = 0.0) {
    AirSum o;
    const uint layers = air->layers, covering = air->covering, moments = air->moments, words = airWords(air);
    AirLayer* layer = (AirLayer*)(air + 1);
    AirRow* row = (AirRow*)(layer + layers);
    uint* bits = airBits(air) + words * airTile(air, place);
    const float2 q = place * air->scale + air->first, half_ = air->half_;
    const uint coverWords = (covering + 31u) / 32u;
    float all = 0.0, sum = 0.0, lit = 0.0;  // of what covers: its optical depth, and its shares, of which `lit` are scene light's
    o.light = float3(0), o.plain = float3(0), o.adds = float3(0), o.hides = float3(1);
    for (uint w = 0; w < words; ++w)
        for (uint left = bits[w]; left != 0u; left &= left - 1u) {
            const uint k = 32u * w + firstbitlow(left);
            const AirLayer l = layer[k];
            const bool covers = (l.kind & AIR_COVERS) != 0u, shown = (l.kind & AIR_SHOWN) != 0u;
            const AirRow line = airRow(row + k * moments, moments, t);
            bool asks = false;
            for (uint v = 0; v < coverWords; ++v) asks = asks || airOthers(bits, covering, v, k) != 0u;
            float amount, gone = 0.0;
            float2 at = float2(0);
            if ((l.kind & AIR_KIND) >= AIR_CONE) {
                AirLight r;
                if (!airLight(l, line, q, s, r)) continue;
                amount = r.amount, at = r.at;
            } else {
                AirRun r;
                if (!airRun(l, line, q, s, half_, r)) continue;
                amount = min(r.run(s) - r.run(0.0), covers ? 80.0 : 1e30);
                if (!(amount > 0.0)) continue;
                gone = 1.0 - exp(-amount);
                if (asks)
                    at = covers ? float2(r.reach(0.0, -log(1.0 - 0.2113249 * gone)), r.reach(0.0, -log(1.0 - 0.7886751 * gone)))
                                : float2(r.reach(0.0, 0.2113249 * amount), r.reach(0.0, 0.7886751 * amount));
            }
            float2 before = float2(0);
            for (uint v = 0; v < coverWords; ++v)
                for (uint others = airOthers(bits, covering, v, k); others != 0u; others &= others - 1u) {
                    const uint j = 32u * v + firstbitlow(others);
                    AirRun c;
                    if (!airRun(layer[j], airRow(row + j * moments, moments, t), q, s, half_, c)) continue;
                    const float from = c.run(0.0);
                    before += clamp(float2(c.run(at.x), c.run(at.y)) - from, 0.0, c.run(s) - from);
                }
            const float seen = 0.5 * (exp(-before.x) + exp(-before.y));
            if (covers) {
                const float share = gone * seen;
                all += amount, sum += share;
                if (shown) o.plain += share * l.colour;
                else o.light += share * l.colour, lit += share;
            } else if (shown) o.hides *= 1.0 - saturate(amount * seen * l.colour);
            else o.adds += amount * seen * l.colour;
        }
    const float through = exp(-all), right = all > 0.0 ? (1.0 - through) / max(sum, 1e-20) : 0.0;
    o.light *= right, o.plain *= right, o.weight = right * lit, o.left = through;
    return o;
}
// What a surface there is seen through.
Air airOver(AirSum a) {
    Air o;
    o.light = a.light, o.weight = a.weight, o.shown = a.plain;
    o.left = a.left, o.leftShown = float3(a.left), o.leftWeight = a.left;
    // Light adds to scene light and dims none of it. Over what is shown as it is, it takes as much of the pixel as it is
    // bright; light that is itself shown lies over it as `screen` does.
    if (any(a.adds > 0.0)) {
        const float rest = exp(-max(a.adds.x, max(a.adds.y, a.adds.z)));
        o.light += a.adds;
        o.weight = 1.0 - (1.0 - o.weight) * rest;
        o.shown *= rest, o.leftShown *= rest, o.leftWeight *= rest;
    }
    if (any(a.hides < 1.0)) {
        const float rest = min(a.hides.x, min(a.hides.y, a.hides.z));
        o.shown = 1.0 - (1.0 - o.shown) * a.hides, o.leftShown *= a.hides;
        o.light *= rest, o.weight *= rest, o.left *= rest, o.leftWeight *= rest;
    }
    return o;
}
Air airTo(AirHead* air, float2 place, float s, float t = 0.0) { return airOver(airSum(air, place, s, t)); }
// What is shown of a bare background, whose own light is taken for what the look develops to it: then a glow before it is
// what the same glow is before a wall of that colour. What the look can't give of the background is carried along, so where
// the air holds nothing the background is just itself.
float3 airBare(AirHead* air, AirSum a, float3 background) {
    float3 o = a.plain;
    const float3 light = a.light + a.adds;
    if (any(light > 0.0)) {
        const float rest = max(a.left + a.weight, 1e-6);  // what no mist covers that is shown as it is
        o += rest * developed(air->look, (light + a.left * air->behind) / rest) + a.left * (background - air->shownBehind);
    } else o += a.left * background;
    return 1.0 - (1.0 - o) * a.hides;
}

// A pixel's four samples seen through the air. One answer serves those at about one distance `s`, though a mist's own light
// before the farther of them is a little more.
interface AirSamples { [mutating] void seen(uint those, AirSum a); }
void samplesInAir<S : AirSamples>(AirHead* air, float2 place, float s[4], inout S samples, float t = 0.0) {
    uint todo = 15u;
    while (todo != 0u) {
        const uint first = firstbitlow(todo);
        uint those = 1u << first;
        float sum = s[first];
        [ForceUnroll] for (uint i = 0; i < 4; ++i)
            if (i != first && (todo >> i & 1u) != 0u && abs(s[i] - s[first]) <= 0.02 * abs(s[first])) those |= 1u << i, sum += s[i];
        samples.seen(those, airSum(air, place, sum / float(countbits(those)), t));
        todo &= ~those;
    }
}

#ifdef AIR_MOMENTS
bool airIn(AirHead* air, uint tile) {
    const uint words = airWords(air);
    uint any = 0u;
    for (uint w = 0; w < words; ++w) any |= airBits(air)[words * tile + w];
    return any != 0u;
}
// Of a tile: how often what lies in its air passes by its own width while the shutter is open, and one over that width, px.
float2 airPace(AirHead* air, uint tile) {
    const uint v = airBits(air)[airWords(air) * air->across * air->down + tile];
    return unpackHalf2(v);
}
#endif
