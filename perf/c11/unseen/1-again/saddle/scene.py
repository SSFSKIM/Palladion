"""Why a saddle is not a peak: the sea goes out, and shows both.

A morning passes in under a minute while the sea falls. A summit comes out of it with a ball on it, where the land is level: every way
from there leads down, and one push sends the ball off. A second summit comes out; when the two shores meet, they cross at another
level place, the saddle between them. From there two ways lead down and two lead up, so a ball pushed along the crest comes back,
again and again, until it slips off to the side.

Blue is lower than the level place in its middle, coral is higher, and the gold line is as high as the saddle all along.
"""

import hashlib
import math
import os
import tempfile
from pathlib import Path

import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light

LENGTH = 52.
UP, DOWN, GOLD = "#ff5a2e", "#2f7dff", "#f7ae3c"
LOW, HIGH = "#8b837c", "#f4f1ea"


# ---------------------------------------------------------------- what the stone, the sea and the sky look like
SHADERS = r"""
import palladion.shader;

static const float PI2 = 6.2831853;

// ------------------------------------------------------------------ the land: the same formula as `land` in scene.py
float hill(float2 at, float h, float2 middle, float sa, float sb, float m, float e, float c3, float t3, float c5, float t5) {
    const float2 d = at - middle;
    const float p = d.x, q = d.y, r2 = p * p + q * q;
    const float three = p * (p * p - 3.0 * q * q) * cos(t3) + q * (3.0 * p * p - q * q) * sin(t3);
    const float five = p * (p * p * p * p - 10.0 * p * p * q * q + 5.0 * q * q * q * q) * cos(t5) + q * (5.0 * p * p * p * p - 10.0 * p * p * q * q + q * q * q * q) * sin(t5);
    const float far = sqrt(p * p / sa + q * q / sb + e * e) - e - c3 * three / (1.0 + r2) - c5 * five / ((1.0 + r2) * (1.0 + r2));
    return h * exp(-m * far);
}
float mound(float2 at, float h, float a, float b, float sa, float sb) {
    return h * exp(-((at.x - a) * (at.x - a) / sa + (at.y - b) * (at.y - b) / sb));
}
float land(float2 p) {
    const float2 w = float2(p.x + 0.30 * sin(0.62 * p.y + 0.3), p.y + 0.42 * sin(0.70 * p.x + 0.25));
    float z = hill(w, 3.05, float2(-2.45, 0.0), 1.25, 0.95, 0.80, 0.42, 0.20, 2.4, 0.14, 0.6) + hill(w, 2.35, float2(2.35, 0.0), 1.15, 0.95, 0.80, 0.42, 0.19, 0.5, 0.14, 2.2);
    const float u = w.x + 0.1;
    z += 0.42 * (u * u - w.y * w.y) * exp(-(u * u + w.y * w.y) / 1.5);
    z += mound(p, 1.30, 6.9, -3.0, 1.4, 2.0) + mound(p, 1.18, -7.4, 2.9, 1.5, 1.1) + mound(p, 1.20, 1.6, 6.6, 1.6, 1.0);
    return z + mound(p, 1.9, 0.0, 0.0, 52.0, 26.0) - 2.75;
}
float3 landNormal(float2 p) {
    const float e = 0.01;
    return normalize(float3(land(p - float2(e, 0)) - land(p + float2(e, 0)), land(p - float2(0, e)) - land(p + float2(0, e)), 2.0 * e));
}

// ------------------------------------------------------------------ noise
float hash(int2 c) {
    uint h = uint(c.x) * 374761393u + uint(c.y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xffffffu) / 16777215.0;
}
float noise(float2 p) {
    const float2 f = floor(p), t = p - f, s = t * t * (3.0 - 2.0 * t);
    const int2 c = int2(f);
    return lerp(lerp(hash(c), hash(c + int2(1, 0)), s.x), lerp(hash(c + int2(0, 1)), hash(c + int2(1, 1)), s.x), s.y);
}

// ------------------------------------------------------------------ the sky: also what the sea mirrors
struct Air {
    float3 zenith, horizon, glow, sun;
};
float3 sky(Air a, float3 d) {
    d = normalize(d);
    const float up = max(d.z, 0.0);
    float3 c = lerp(a.horizon, a.zenith, 1.0 - exp(-8.0 * up));
    const float near = max(dot(d, normalize(float3(a.sun.x, a.sun.y, 0.02))), 0.0);
    const float beside = max(dot(d, a.sun), 0.0);
    // Thin sheets of cloud, low over the sea, lit from behind where the sun is.
    const float round = atan2(d.y, d.x);
    const float sheet = 0.5 * noise(float2(6.0 * round, 46.0 * up)) + 0.3 * noise(float2(15.0 * round + 7.0, 110.0 * up)) + 0.2 * noise(float2(41.0 * round, 260.0 * up));
    const float cloud = smoothstep(0.46, 0.74, sheet) * smoothstep(0.004, 0.05, up) * exp(-5.0 * up);
    c = lerp(c, c * float3(0.70, 0.62, 0.74) + a.glow * (0.08 + 0.75 * pow(near, 24.0)), 0.75 * cloud);
    c += a.glow * (0.50 * pow(near, 7.0) + 0.9 * pow(near, 60.0)) * exp(-5.0 * up);
    c += a.glow * (1.1 * pow(beside, 500.0) + 1.6 * pow(beside, 5000.0) + 18.0 * smoothstep(0.99984, 0.99991, beside));
    return c;
}

// ------------------------------------------------------------------ the stone, before any lamp
// A contour line every so much height, as wide on level ground as on a slope: `half` and `px` lie in the plan.
float contour(float z, float every, float slope, float half, float px) {
    const float off = abs(frac(z / every + 0.5) - 0.5) * every / max(slope, 0.12);
    return (1.0 - smoothstep(half, half + 1.3 * px + 1e-5, off)) * resolved(every / max(slope, 0.12), px);
}
float sq(float x) { return x * x; }
float3 stoneAt(float3 q, float3 low, float3 high) {
    // Beds of chalk, a little tilted and uneven, with darker seams between some of them.
    const float layer = q.z + 0.03 * q.x + 0.05 * noise(q.xy * 1.3) + 0.018 * noise(q.xy * 4.1);
    const float bed = 0.55 * noise(float2(layer * 7.0, 3.5)) + 0.45 * noise(float2(layer * 19.0, 8.5));
    const float share = smoothstep(-1.1, 1.0, q.z + 0.9 * (bed - 0.5));
    return lerp(low, high, share) * (0.80 + 0.30 * bed);
}

struct Stone : ISurfaceMaterial {
    struct Params {
        [Color] float3 low, high, up, down, gold;
        float level;
        float3 peak, col;           // the two level places
        float2 reach, bright;       // how far the rays from each have come, and how bright they are
        float2 pulse;               // how far a brighter stretch of them has run
        float crossing;             // the contour through the pass
        float rays;                 // how many
    };
    static const uint reads = 0;

    // The rays from one level place: a colour, and how much of it there is.
    static float4 rays(Params p, float2 q, float z, float3 centre, float reach, float pulse, float px) {
        const float2 d = q - centre.xy;
        const float r = length(d);
        const float a = atan2(d.y, d.x) / PI2 * p.rays;
        const float off = abs(a - round(a)) / p.rays * PI2 * r;
        const float half = 0.010;
        float line = 1.0 - smoothstep(half, half + 1.3 * px + 1e-5, off);
        line *= smoothstep(0.10, 0.20, r) * (1.0 - smoothstep(reach - 0.02, reach, r)) * step(1e-3, reach);
        const float by = clamp((z - centre.z) / 0.11, -1.0, 1.0);
        const float3 c = by > 0.0 ? lerp(p.high, p.up, by) : lerp(p.high, p.down, -by);
        const float run = exp(-sq((r - pulse) / 0.13));
        return float4(c * (1.0 + 1.6 * run), line);
    }

    static float rough(float3 q) {
        return noise(q.xy * 7.0) + noise(q.xz * 7.0 + 31.0) + noise(q.yz * 7.0 + 57.0) + 0.5 * (noise(q.xy * 17.0) + noise(q.xz * 17.0 + 11.0) + noise(q.yz * 17.0 + 23.0));
    }

    static Material eval(Params p, MaterialPoint at) {
        const float3 q = at.position;
        const float px = max(length(at.positionX.xy), length(at.positionY.xy));
        float3 c = stoneAt(q, p.low, p.high);
        const float3 up = landNormal(q.xy);
        const float slope = length(up.xy) / up.z;
        const float drawn = smoothstep(0.18, 0.50, slope);
        c *= 1.0 - drawn * (0.22 * contour(q.z, 0.1, slope, 0.004, px) + 0.28 * contour(q.z, 0.5, slope, 0.008, px));
        const float wet = 1.0 - smoothstep(0.0, 0.24, q.z - p.level + 0.05 * noise(q.xy * 3.0));
        c *= lerp(float3(1.0), float3(0.50, 0.45, 0.42), wet);
        float3 e = 0.0;
        const float4 a = rays(p, q.xy, q.z, p.peak, p.reach.x, p.pulse.x, px), b = rays(p, q.xy, q.z, p.col, p.reach.y, p.pulse.y, px);
        c = lerp(c, min(a.rgb, 1.0), a.w * p.bright.x);
        c = lerp(c, min(b.rgb, 1.0), b.w * p.bright.y);
        e += a.rgb * a.w * p.bright.x * 0.35 + b.rgb * b.w * p.bright.y * 0.35;
        const float off = abs(q.z - p.col.z) / sqrt(slope * slope + 0.02);
        const float cross = 1.0 - smoothstep(0.009, 0.009 + 1.4 * px + 1e-5, off);
        const float halo = exp(-sq(off / 0.10)) * 0.22;
        c = lerp(c, 0.8 * p.gold, 0.92 * cross * saturate(3.0 * p.crossing));
        e += p.gold * (cross + halo) * max(p.crossing - 0.3, 0.0);
        // The grain of the stone, as the lamp finds it.
        const float g = 0.02;
        const float3 grain = float3(rough(q + float3(g, 0, 0)) - rough(q - float3(g, 0, 0)), rough(q + float3(0, g, 0)) - rough(q - float3(0, g, 0)),
                                    rough(q + float3(0, 0, g)) - rough(q - float3(0, 0, g))) / (2.0 * g);
        const float3 n = normalize(up - (grain - up * dot(grain, up)) * 0.0028 * resolved(0.12, px) * (1.0 - wet));
        return metalRough(c, 0.0, lerp(0.80, 0.24, wet)).emitting(e).withNormal(n);
    }
};

// ------------------------------------------------------------------ a ball, with a pale band by which it is seen to roll
struct Ball : ISurfaceMaterial {
    struct Params {
        [Color] float3 gold, band;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY)) + 1e-5;
        const float off = abs(at.own.z);
        const float3 c = lerp(p.band, p.gold, smoothstep(0.17 - px, 0.17 + px, off)) * (1.0 - 0.55 * (1.0 - smoothstep(0.03, 0.03 + 1.5 * px, abs(off - 0.20))));
        return metalRough(c, 0.0, 0.20).emitting(0.10 * c);
    }
};

// ------------------------------------------------------------------ the sea
struct Sea : ISurfaceMaterial {
    struct Params {
        [Color] float3 low, high, deep, shoal, foam;
        float3 zenith, horizon, glow, sun, sunlight;
        float3 eye;
        float clock;
        float swell;
        float4 rings[5];            // where something broke the surface: x, y, when, how strongly
    };
    static const uint reads = 0;

    // How the water leans: long swells, and a chop of drifting noise on them. `lost`: what is too fine to be drawn there.
    static float chop(float2 q, float t) { return noise(q + float2(0.9 * t, 0.35 * t)) + noise(1.37 * float2(q.x * 0.8 - q.y * 0.6, q.x * 0.6 + q.y * 0.8) - float2(0.8 * t, -0.2 * t)); }
    static float2 wave(Params p, float2 q, float px, out float lost) {
        float2 g = 0.0;
        float2 dir = float2(0.8, 0.6);
        float k = 0.9;
        lost = 0.0;
        for (int i = 0; i < 5; ++i) {
            const float2 bent = q + float2(0.8 * sin(0.43 * q.y + 1.3 * i) + 0.3 * sin(1.3 * q.x + i), 0.8 * sin(0.39 * q.x - 1.9 * i) + 0.3 * sin(1.2 * q.y - i));
            g += 0.9 * dir * cos(dot(dir, bent) * k + p.clock * sqrt(9.8 * k) * 0.30 + float(i) * 1.7) * resolved(PI2 / k, px);
            dir = float2(dir.x * 0.32 - dir.y * 0.947, dir.x * 0.947 + dir.y * 0.32);
            k *= 1.55;
        }
        float f = 2.2, h = 1.0;
        for (int j = 0; j < 4; ++j) {
            const float seen = resolved(1.3 / f, px);
            lost += h * (1.0 - seen);
            if (seen > 0.01) {
                const float2 o = q * f * float2(0.8, 1.15) + 17.0 * j;
                const float t = p.clock * sqrt(f) * 0.42;
                const float e = 0.12;
                g += h * seen * float2(chop(o + float2(e, 0), t) - chop(o - float2(e, 0), t), chop(o + float2(0, e), t) - chop(o - float2(0, e), t)) / (2.0 * e) * 1.1;
            }
            f *= 2.1;
            h *= 0.80;
        }
        return g;
    }
    static float2 broken(Params p, float2 q) {
        float2 g = 0.0;
        for (int i = 0; i < 5; ++i) {
            const float4 ring = p.rings[i];
            const float age = p.clock - ring.z;
            if (age <= 0.0 || age > 6.0) continue;
            const float2 d = q - ring.xy;
            const float r = max(length(d), 0.02), front = r - 0.75 * age;
            const float hill = exp(-sq(front / (0.16 + 0.07 * age))) * exp(-0.75 * age) / sqrt(0.25 + r);
            g += d / r * cos(17.0 * front) * hill * ring.w * smoothstep(0.0, 0.15, age);
        }
        return g;
    }

    static Material eval(Params p, MaterialPoint at) {
        Air air;
        air.zenith = p.zenith; air.horizon = p.horizon; air.glow = p.glow; air.sun = p.sun;
        const float3 q = at.position;
        const float px = max(length(at.positionX.xy), length(at.positionY.xy));
        const float3 seen = normalize(q - p.eye);
        const float far = length(q - p.eye);
        const float depth = max(q.z - land(q.xy), 0.0);
        const float3 shore = landNormal(q.xy);
        const float slope = max(length(shore.xy) / shore.z, 0.15);
        const float calm = lerp(0.25, 1.0, smoothstep(0.0, 0.5, depth));
        float lost;
        const float2 g = wave(p, q.xy, px, lost) * p.swell * calm + broken(p, q.xy);
        const float3 n = normalize(float3(-g, 1.0));

        // What it mirrors: the land, or the sky.
        float3 r = reflect(seen, n);
        r.z = max(r.z, 0.003) + 0.02 * lost * p.swell * 3.0;
        r = normalize(r);
        float3 mirrored = sky(air, r);
        float s = 0.02;
        for (int i = 0; i < 56; ++i) {
            const float3 h = q + r * s;
            const float over = h.z - land(h.xy);
            if (over < 0.004 * s) {
                const float3 m = landNormal(h.xy);
                mirrored = 0.65 * stoneAt(h, p.low, p.high) * (0.32 * p.sunlight * max(dot(m, p.sun), 0.0) + 0.8 * p.zenith + 0.15 * p.horizon);
                break;
            }
            s += clamp(over * 0.55, 0.025, 0.6);
            if (h.z > 2.4 || s > 14.0) break;
        }

        // What lies under it, as far as light comes back from there.
        const float3 t = refract(seen, n, 1.0 / 1.33);
        float d = 0.0;
        for (int i = 0; i < 20; ++i) {
            const float3 h = q + t * d;
            const float over = h.z - land(h.xy);
            if (over < 0.003) break;
            d += clamp(over * 0.75, 0.01, 0.4);
        }
        const float3 floor = q + t * d;
        const float net = pow(max(0.5 + 0.5 * sin(5.0 * floor.x + 2.2 * sin(3.1 * floor.y + p.clock) + p.clock) * sin(5.6 * floor.y + 2.0 * sin(2.7 * floor.x - 0.8 * p.clock)), 0.001), 3.0);
        const float3 bed = stoneAt(floor, p.low, p.high) * float3(0.55, 0.54, 0.53) * (1.0 - 0.25 * contour(floor.z, 0.1, 0.5, 0.008, px)) * (0.92 + 0.35 * net * smoothstep(0.05, 0.4, depth));
        const float3 through = exp(-d * float3(7.0, 1.8, 1.4));
        const float3 body = lerp(p.deep, p.shoal, exp(-1.9 * depth));
        float3 under = bed * through + body * (1.0 - through);

        const float facing = saturate(-dot(seen, n));
        const float mirror = 0.02 + 0.98 * pow(1.0 - facing, 5.0);

        // The edge: a thin bright line where it wets the stone, and a fainter one that it leaves behind.
        const float away = depth / slope;
        const float torn = noise(q.xy * 7.0 + float2(0.35 * p.clock, 0.0)) * 0.6 + noise(q.xy * 17.0 - float2(0.0, 0.5 * p.clock)) * 0.4;
        const float half = 0.012 + 0.030 * torn;
        float edge = 1.0 - smoothstep(half, half + 0.012 + px, away);
        const float second = 0.11 + 0.05 * sin(0.9 * p.clock + 1.7 * q.x) + 0.03 * torn;
        edge += 0.30 * smoothstep(0.40, 0.70, noise(q.xy * 2.3 + 0.2 * p.clock)) * smoothstep(0.35, 0.8, torn) * (1.0 - smoothstep(0.004, 0.012 + px, abs(away - second)));
        under = lerp(under, p.foam, 0.80 * saturate(edge));

        const float haze = 1.0 - exp(-sq(far / 60.0));
        float3 light = under * (0.55 * p.zenith + 0.10 * p.horizon) * (1.0 - mirror) + mirror * (1.0 - 0.8 * saturate(edge)) * mirrored;
        light = lerp(light, sky(air, normalize(float3(seen.xy, 0.0))), haze);
        return metalRough(under * (1.0 - mirror) * (1.0 - haze), 0.0, 1.0).occluded(0.0).emitting(light);
    }
};

struct Heaven : ISurfaceMaterial {
    struct Params {
        float3 zenith, horizon, glow, sun;
        float3 eye;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        Air air;
        air.zenith = p.zenith; air.horizon = p.horizon; air.glow = p.glow; air.sun = p.sun;
        return metalRough(float3(0.0), 0.0, 1.0).occluded(0.0).emitting(sky(air, normalize(at.position - p.eye)));
    }
};

// Light that spills from what is brightest: the picture goes down to a small one by halves, and up again.
struct Bloom : IFramePasses, IPassSize {
    struct Params {
        [Range(0.0, 4.0)] float radius;  // in the frame's units
        float amount, above;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }

    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 c = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) c.rgb = c.rgb * smoothstep(p.above, 1.0, max(c.r, max(c.g, c.b)));
            mean += 0.25 * c;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(1.0 - (1.0 - saturate(own.rgb)) * (1.0 - saturate(p.amount * mean.rgb)), own.a);
    }
};
"""
LOOK = Path(tempfile.gettempdir()) / f"saddle-{hashlib.sha256(SHADERS.encode()).hexdigest()[:16]}.slang"  # a shader is read from a file
if not LOOK.exists():
    LOOK.with_suffix(f".{os.getpid()}").write_text(SHADERS)
    LOOK.with_suffix(f".{os.getpid()}").replace(LOOK)


# ---------------------------------------------------------------- the land (the shader has the same formula)
def hill(p, q, h, a, b, sa, sb, m, e, c3, t3, c5, t5):
    """A summit with flanks that hollow out, and three and five spurs down them."""
    p, q = p - a, q - b
    r2 = p*p + q*q
    three = p*(p*p - 3*q*q)*math.cos(t3) + q*(3*p*p - q*q)*math.sin(t3)
    five = p*(p*p*p*p - 10*p*p*q*q + 5*q*q*q*q)*math.cos(t5) + q*(5*p*p*p*p - 10*p*p*q*q + q*q*q*q)*math.sin(t5)
    far = np.sqrt(p*p/sa + q*q/sb + e*e) - e - c3*three/(1 + r2) - c5*five/((1 + r2)*(1 + r2))
    return h*np.exp(-m*far)


def mound(p, q, h, a, b, sa, sb):
    return h*np.exp(-((p - a)*(p - a)/sa + (q - b)*(q - b)/sb))


def land(x, y):
    u, v = x + .30*np.sin(.62*y + .3), y + .42*np.sin(.70*x + .25)
    z = hill(u, v, 3.05, -2.45, 0, 1.25, .95, .80, .42, .20, 2.4, .14, .6) + hill(u, v, 2.35, 2.35, 0, 1.15, .95, .80, .42, .19, .5, .14, 2.2)
    z = z + .42*((u + .1)*(u + .1) - v*v)*np.exp(-((u + .1)*(u + .1) + v*v)/1.5)
    z = z + mound(x, y, 1.30, 6.9, -3.0, 1.4, 2.0) + mound(x, y, 1.18, -7.4, 2.9, 1.5, 1.1) + mound(x, y, 1.20, 1.6, 6.6, 1.6, 1.0)
    return z + mound(x, y, 1.9, 0, 0, 52, 26) - 2.75


def slope(q, e=1e-3):
    return np.array([land(q[0] + e, q[1]) - land(q[0] - e, q[1]), land(q[0], q[1] + e) - land(q[0], q[1] - e)])/(2*e)


def level_place(x, y):
    """Where the land is level, near (x, y): a point of it, and the direction in which it bends up the most."""
    p, e = np.array([x, y], float), 1e-3
    for _ in range(30):
        bend = np.column_stack([(slope(p + d) - slope(p - d))/(2*e) for d in np.eye(2)*e])
        p = p - np.linalg.solve(bend, slope(p))
    return (float(p[0]), float(p[1]), float(land(*p))), np.linalg.eigh((bend + bend.T)/2)[1][:, 1]


(PEAK, _), (PASS, RIDGE) = level_place(-2.5, .5), level_place(0, 0)
RIDGE = RIDGE*np.sign(RIDGE[0])


# ---------------------------------------------------------------- the two balls: they roll on the land, by its slope
BALL, G, STEP = .078, 7.5, 1/240


def roll(p, v, seconds, drag=.12, sea=None):
    """Positions in the plan of a ball from p with velocity v, 240 a second: z'' follows the slope, 5/7 of it for a ball that rolls."""
    p, v, out = np.array(p, float), np.array(v, float), []
    for i in range(int(seconds/STEP)):
        out.append(p.copy())
        s = slope(p)
        wet = sea is not None and land(*p) + BALL < sea(i*STEP)
        v = v + STEP*(-5/7*G*s/(1 + s @ s) - (drag + wet)*v)
        p = p + STEP*v
    return np.array(out)


def rock(swing, seconds, drag=.10):
    """The same along the crest of the ridge: up one side, back through the pass, up the other."""
    lines = []
    for way in (1, -1):                                              # the crest climbs from the pass the steepest way
        p, line = np.array(PASS[:2]) + way*RIDGE*.02, [np.array(PASS[:2])]
        for _ in range(700):
            line.append(p.copy())
            s = slope(p)
            p = p + .0025*s/np.linalg.norm(s)
        lines.append(np.array(line))
    crest = np.vstack([lines[1][:0:-1], lines[0]])
    far = np.append(0, np.cumsum(np.linalg.norm(np.diff(crest, axis=0), axis=1))); far = far - far[len(lines[1]) - 1]
    rise = np.gradient(land(*crest.T), far)
    s, v, out = 0., swing, []
    for _ in range(int(seconds/STEP)):
        out.append(s)
        m = np.interp(s, far, rise)
        v += STEP*(-5/7*G*m/(1 + m*m) - drag*v)
        s += STEP*v
    out = np.array(out)
    return np.column_stack([np.interp(out, far, crest[:, k]) for k in (0, 1)])


def resting(place, start, path):
    """Where the ball is, 60 times a second over the film, and how it is turned: at its place, and from `start` on along `path`."""
    t = np.arange(int(LENGTH*60) + 1)/60
    i = np.clip(((t - start)/STEP).astype(int), 0, len(path) - 1)
    x, y = np.where((t < start)[:, None], np.array(place[:2]), path[i]).T
    e = 1e-3
    n = np.stack([land(x - e, y) - land(x + e, y), land(x, y - e) - land(x, y + e), np.full(len(x), 2*e)], 1)
    n = n/np.linalg.norm(n, axis=1)[:, None]
    at = np.column_stack([x, y, land(x, y)]) + n*BALL
    turn = [np.array([.10, -.19, 0., .9767])]                           # its band leans at first, and then it rolls without slipping
    for step, up in zip(np.diff(at, axis=0), n):
        way = np.cross(up, step)
        angle = np.linalg.norm(way)/BALL
        ax, w = way/max(np.linalg.norm(way), 1e-12)*math.sin(angle/2), math.cos(angle/2)
        v, u = turn[-1][:3], turn[-1][3]
        turn.append(np.append(w*v + u*ax + np.cross(ax, v), w*u - ax @ v))
    return at, np.array(turn)


# ---------------------------------------------------------------- what changes with time, each by its moments
def curve(moments, soft=.9):
    """A value that goes through `moments`, {second: value}, softened over `soft` seconds, so that nothing starts or stops with a jerk."""
    t = np.arange(-6*60, int(LENGTH*60) + 6*60 + 1)/60
    raw = np.interp(t, list(moments), list(moments.values()))
    k = np.exp(-.5*(np.arange(-360, 361)/60/soft)**2)
    return np.convolve(raw, k/k.sum(), "valid")


def follow(values):
    return X.sampled(X.SampledTable(0, LENGTH, values), X.time())


def track(moments, soft=.9):
    return follow(curve(moments, soft))


FALLS = curve({0: PEAK[2] + .34, 1.2: PEAK[2] + .22, 3: PEAK[2] - .05, 7: 1.05, 11: .53, 14: .50, 19: PASS[2] + .08, 21.8: PASS[2] + .003, 25.5: PASS[2] - .003,
               29: -.20, 33: -.55, 52: -.70}, .55)
sea_level = follow(FALLS)
sea_at = lambda t: float(np.interp(t, np.arange(len(FALLS))/60, FALLS))

NUDGE1, NUDGE2 = 12.6, 31.8                                          # when a ball gets a push
OFF = NUDGE2 + 4.625                                                 # when the second one, back in the pass, begins to leave the crest
REACH, RAYS = 1.0, 24                                                # how far the pearls go, and how many there are
fall1 = roll(np.array(PEAK[:2]), .10*np.array([math.cos(-1.92), math.sin(-1.92)]), 12, sea=lambda t: sea_at(NUDGE1 + t))  # between two pearls
ridge = rock(1.42, OFF - NUDGE2)
last = (ridge[-1] - ridge[-9])/(8*STEP)
across = np.array([RIDGE[1], -RIDGE[0]])
fall2 = roll(ridge[-1], last + .037*across, 12, drag=.10, sea=lambda t: sea_at(OFF + t))
(ball1, turn1), (ball2, turn2) = resting(PEAK, NUDGE1, fall1), resting(PASS, NUDGE2, np.vstack([ridge, fall2]))


def under(at, start):
    """When and where a ball goes under."""
    i = next(i for i in range(int(start*60), len(at)) if at[i, 2] < FALLS[i])
    return at[i, 0], at[i, 1], i/60


SINK1, SINK2 = under(ball1, NUDGE1), under(ball2, OFF)
born = lambda place, up: next(i for i in range(len(FALLS)) if FALLS[i] < place[2] + up)/60

peak_reach = REACH*X.smoothstep(X.time(), over=(7, 11.5))
pass_reach = REACH*X.smoothstep(X.time(), over=(25.5, 31))
KEYS = (0, 6, 12, 16, 21, 26, 33, 38.5, 46, 52)
azimuth = track(dict(zip(KEYS, (-60, -66, -82, -92, -98, -84, -62, -64, -78, -88))), 1.5)
elevation = track(dict(zip(KEYS, (5, 11, 22, 28, 33, 31, 27, 28, 32, 33))), 1.5)
distance = track(dict(zip(KEYS, (9.5, 8.4, 6.8, 8.0, 8.8, 6.4, 5.0, 6.6, 10.4, 10.9))), 1.5)
look = [track(dict(zip(KEYS, at)), 1.5) for at in zip(
    (-2.4, .4, 2.35), (-2.5, .4, 1.8), (-2.3, .35, 1.4), (-1.5, .2, 1.0), (-.25, 0, .55), (-.1, .1, .40), (-.1, .15, .38), (-.1, -.35, .02), (-.45, .1, .46), (-.4, .1, .44))]

# ---------------------------------------------------------------- light and air: a day passes while the sea goes out
def colours(moments, soft=1.5):
    return tuple(track({t: c[k] for t, c in moments.items()}, soft) for k in range(3))


sun_way, sun_up = track({0: 121, 6: 130, 13: 165, 20: 206, 34: 214, 52: 220}, 2.)*P.DEGREES, track({0: 4, 6: 8.5, 13: 21, 20: 28, 34: 29, 45: 21, 52: 17}, 2.)*P.DEGREES
SUN = (X.cos(sun_up)*X.cos(sun_way), X.cos(sun_up)*X.sin(sun_way), X.sin(sun_up))
sunlight = colours({0: (3.0, 1.3, .55), 2.5: (5.8, 2.8, 1.2), 7: (7.5, 4.6, 2.4), 20: (9.2, 7.0, 4.9), 34: (9.4, 7.2, 5.1), 45: (10., 6.6, 3.9), 52: (10., 5.9, 3.1)})
zenith = colours({0: (.075, .115, .30), 10: (.070, .15, .37), 25: (.075, .20, .46), 36: (.075, .19, .44), 47: (.065, .18, .48)})
horizon = colours({0: (.82, .40, .27), 10: (.74, .48, .38), 25: (.58, .60, .62), 36: (.60, .58, .57), 47: (.45, .45, .62)})
glow = colours({0: (1.5, .62, .20), 10: (1.1, .55, .24), 25: (.45, .34, .24), 36: (.5, .35, .22), 47: (1.0, .5, .22)})
air = dict(zenith=zenith, horizon=horizon, glow=glow, sun=SUN)
sun = Light(kind="directional", key="sun", casts_shadows=True, angular_size=.02)
q, lean = sun_way/2, (math.pi/2 - sun_up)/2
sun.rotation = (-X.sin(q)*X.sin(lean), X.cos(q)*X.sin(lean), X.sin(q)*X.cos(lean), X.cos(q)*X.cos(lean))
sun.color, sun.illuminance = sunlight, 1.
round_ = Light(kind="sky", key="sky", color=(.30, .46, .95), casts_shadows=True)
round_.illuminance = track({0: .45, 10: .65, 25: .85}, 2.)

scene = P.Scene(fps=60, background="#20304a")
view = scene.camera
view.set(look_at=tuple(look), distance=distance, azimuth=azimuth*P.DEGREES, elevation=elevation*P.DEGREES, fov=34*P.DEGREES)
a, e = azimuth*P.DEGREES, elevation*P.DEGREES
eye = (look[0] + distance*X.cos(e)*X.cos(a), look[1] + distance*X.cos(e)*X.sin(a), look[2] + distance*X.sin(e))

rings = [(*PEAK[:2], born(PEAK, 2*BALL), .10), (*PEAK[:2], born(PEAK, 0), .16), (*SINK1, .5), (*PASS[:2], born(PASS, 2*BALL), .10), (*SINK2, .5)]
stone = P.ShaderMaterial(LOOK, "Stone", values=dict(
    low=LOW, high=HIGH, up=UP, down=DOWN, gold=GOLD, level=sea_level, peak=PEAK, col=PASS, reach=(peak_reach, pass_reach), bright=(1., 1.),
    pulse=(X.mod(X.time() - 42, 3.)*.75 - .3, X.mod(X.time() - 42, 3.)*.75 - .3),
    crossing=track({20.6: 0, 22.4: 2.2, 24.5: 1.5, 28.5: .4, 52: .4}, .5), rays=float(RAYS)))
water = P.ShaderMaterial(LOOK, "Sea", values=dict(
    low=LOW, high=HIGH, deep="#042f55", shoal="#2faab8", foam="#fff4e4", sunlight=sunlight, eye=eye, clock=X.time(), swell=.030, rings=rings, **air))
heaven = P.ShaderMaterial(LOOK, "Heaven", values=dict(eye=eye, **air))

ground = P.ParametricSurface(lambda u, v: (u, v, land(u, v)), u_range=(-9.5, 9.5), v_range=(-7.5, 8.5), resolution=(420, 360), material=stone, key="land")
sea = P.ParametricSurface(lambda u, v: (u, v, sea_level), u_range=(-160, 160), v_range=(-160, 160), resolution=(4, 4), material=water, casts_shadows=False, key="sea")
dome = P.Sphere(radius=200, material=heaven, casts_shadows=False, key="heaven")
dome.node.double_sided = True


# ---------------------------------------------------------------- pearls
def pearls(place, reach, key, n=RAYS, r=.05):
    cx, cy, cz = place
    up, down, white = P.ManimColor(UP), P.ManimColor(DOWN), P.ManimColor(HIGH)

    def at(row):
        a = row.number*(math.tau/n)
        x, y = cx + reach*X.cos(a), cy + reach*X.sin(a)
        return x, y, land(x, y) + r*.9

    def tint(row):
        by = X.clip((row.place[2] - r*.9 - cz)/.11, -1, 1)
        return P.interpolate_color(P.interpolate_color(white, down, X.maximum(-by, 0)), up, X.maximum(by, 0))

    def one(row):
        ball = P.Sphere(radius=r, color=row.tint, roughness=.25)
        ball.node.emission = tuple(.25*c*c for c in row.tint)
        return ball
    return P.Copies(one, P.Rows(n, place=at, tint=tint, size=lambda row: X.smoothstep(reach, over=(.02, .2))), key=key)


balls = []
gold = P.ShaderMaterial(LOOK, "Ball", values=dict(gold=GOLD, band="#fff3dc"))
for i, (path, turn) in enumerate(((ball1, turn1), (ball2, turn2))):
    ball = P.Sphere(radius=BALL, material=gold, key=f"ball{i}")
    ball.node.translation = tuple(follow(path[:, k]) for k in range(3))
    ball.node.rotation = tuple(follow(turn[:, k]) for k in range(4))
    balls.append(ball)

scene.add(dome, ground, sea, pearls(PEAK, peak_reach, "peak pearls"), pearls(PASS, pass_reach, "pass pearls"), *balls, P.Mobject(sun), P.Mobject(round_))


view.add_effects(P.ShaderEffect(LOOK, "Bloom", values=dict(radius=.9, amount=.30, above=.62)))


# ---------------------------------------------------------------- two names, as on a map
def name(words, at, shown, buff):
    text = P.Text(words, font_size=36, slant=P.ITALIC, color="#fff6e6", shadow=P.Shadow(color="#04202c", opacity=.55, blur=.25, offset=(0, 0)))
    view.label(text, at=at, side=P.UP, buff=buff)
    text.set_opacity(track(shown, .35))
    scene.add(text)


name("peak", (*PEAK[:2], PEAK[2] + 2*BALL), {8.2: 0, 9: 1, 14.2: 1, 15: 0, 43.6: 0, 44.6: 1}, .18)
name("saddle", (*PASS[:2], PASS[2] + .62), {22.4: 0, 23.4: 1, 30.4: 1, 31.2: 0, 44.6: 0, 45.6: 1}, .2)
scene.wait(LENGTH)

if __name__ == "__main__":
    P.run(scene)
