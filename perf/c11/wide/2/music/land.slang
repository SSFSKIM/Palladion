import palladion.shader;
import palladion.space;

// The page: paper with a stave printed on it, and the land it becomes. The lines are worked out where they lie, not drawn in a picture,
// so they are as sharp at a hand's breadth as on the far hill.
struct Paper : ISurfaceMaterial {
    struct Params {
        float bend, start, wide, slope;     // how far the staves have swung round, and where they do
        float apart, space, inner;          // from system to system, from line to line, from the middle of a system to its first line
        float thick;                        // of a line
        float tooth;                        // how rough the paper is
        float through;                      // how much of the sun comes through it
        float3 sun;                         // where it stands
        [Color] float3 paper, ink, warm;
        float4 bars[8];                    // x, the system, half the width; and 0 or 1, whether it is there
    };
    static const uint reads = 0;

    static float swing(Params p, float x) {
        const float a = (x - p.start) / p.wide;
        return p.bend * p.slope * p.wide * (a > 20.0 ? a : log(1.0 + exp(a)));
    }
    // how much of a pixel `foot` wide about `at` lies within `half` of 0
    static float within(float at, float half, float foot) {
        const float f = max(foot, 1e-5);
        return saturate((min(at + 0.5 * f, half) - max(at - 0.5 * f, -half)) / f);
    }
    static float height(float3 at, float w, uint seed) {
        return noise(seed, at * float3(1.0, 1.7, 1.0) * 9.0, 9.0 * w, 4) + 0.5 * noise(seed + 3u, at * float3(2.2, 0.8, 1.0) * 2.0, 2.0 * w, 3);
    }

    static Material eval(Params p, MaterialPoint at) {
        const float3 o = at.own;
        const float v = o.y - swing(p, o.x);
        const float vx = o.y + at.ownX.y - swing(p, o.x + at.ownX.x), vy = o.y + at.ownY.y - swing(p, o.x + at.ownY.x);
        const float foot = length(float2(vx - v, vy - v)) * 1.1;
        const float system = floor(v / p.apart + 0.5);
        const float r = abs(v - p.apart * system);              // from the middle of the system
        float inked = 0.0;
        for (int i = 0; i < 5; ++i)
            inked += within(r - p.inner - p.space * float(i), 0.5 * p.thick, foot);
        const float footx = length(float2(at.ownX.x, at.ownY.x)) * 1.1;
        const float outer = p.inner + 4.0 * p.space + 0.5 * p.thick;
        for (int i = 0; i < 8; ++i)
            if (p.bars[i].w > 0.5 && abs(p.bars[i].y - system) < 0.5)
                inked = max(inked, within(o.x - p.bars[i].x, p.bars[i].z, footx) * within(r, outer, foot));
        inked = saturate(inked);

        const float w = max(length(at.ownX), length(at.ownY));
        const float3 flat = float3(o.xy, 0.0);
        const float e = max(0.012, w);
        const float h = height(flat, w, 5u), hx = height(flat + float3(e, 0, 0), w, 5u), hy = height(flat + float3(0, e, 0), w, 5u);
        // no grain where the paper turns away from the sun: single bumps would catch it there and glitter
        const float near = resolved(0.22, w) * saturate(1.3 - 14.0 * w) * smoothstep(0.03, 0.14, dot(at.normal, p.sun));
        float3 n = normalize(at.normal - p.tooth * near * 0.02 * float3(hx - h, hy - h, 0.0) / e);
        const float cloud = noise(11u, flat * 0.35, 0.35 * w, 4);
        const float fibre = noise(17u, flat * float3(14.0, 3.0, 1.0), 14.0 * w, 2);
        float3 c = p.paper * (0.93 + 0.10 * cloud + 0.05 * (fibre - 0.5) + 0.05 * (h - 0.75));
        c = lerp(c, p.ink * (0.9 + 0.3 * fibre), inked * 0.94);
        // ink is as dark in the sun as in the shade: it is asked for its light turned away from the lamp
        n = normalize(lerp(n, n - p.sun * (max(dot(n, p.sun), 0.0) + 0.02), inked));
        // light that comes through the paper from behind, where it turns its back to the sun
        const float back = saturate(0.35 - dot(at.normal, p.sun));
        return metalRough(c, 0.0, 0.95).withNormal(n).emitting(p.through * back * p.warm * (c * (1.0 - inked)));
    }
};

// The sky: colours by height, the light that gathers about the sun, and its disc.
struct Sky : ISurfaceMaterial {
    struct Params {
        float3 sun;
        [Color] float3 low, middle, high, aura, disc, edge, cloud;
        float size, bright, light;          // the disc's radius, how bright it is, and all the rest
        float3 eye;
        float drift;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 d = normalize(at.position - p.eye), s = normalize(p.sun);
        const float up = max(asin(clamp(d.z, -1.0, 1.0)), -0.1);
        const float off = acos(clamp(dot(d, s), -1.0, 1.0));
        const float grain = noise(23u, d * 26.0, 0.02, 4) - 0.5;
        const float u = up + 0.05 * grain;
        float3 c = lerp(p.low, p.middle, smoothstep(0.0, 0.17, u));
        c = lerp(c, p.high, smoothstep(0.08, 0.60, u + 0.18 * off));
        // thin high clouds, drawn out along the horizon and lost near the sun
        const float round = atan2(d.y, d.x);
        const float veil = noise(31u, float3(round * 5.0 + p.drift, up * 30.0, 3.0), 0.02, 5);
        const float bands = smoothstep(0.42, 0.72, veil) * smoothstep(0.02, 0.10, up) * smoothstep(0.42, 0.22, up);
        c = lerp(c, p.cloud, 0.55 * bands);
        c += p.aura * (1.25 * exp(-max(off - p.size, 0.0) / 0.045) + 0.42 * exp(-off / 0.22));
        const float px = max(length(at.ownX), length(at.ownY)) / max(length(at.own), 1e-4);
        const float disc = saturate(0.5 + (p.size - off) / max(px, 1e-5));
        const float down = saturate(0.5 - 0.5 * (d.z - s.z) / p.size);
        c = lerp(c * p.light, lerp(p.disc, p.edge, 0.75 * down * down + 0.25 * pow(saturate(off / p.size), 3.0)) * p.bright, disc);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(c);
    }
};
