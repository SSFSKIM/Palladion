import palladion.shader;
import palladion.space;

static const float3 kTakes = float3(1.0, 0.38, 0.12);  // what copper in water takes of red, green and blue

// The light that somebody has put up behind the glass, by the way one looks: `near` at `heart` and `far` away from it.
float3 lightBehind(float3 way, float3 heart, float3 near, float3 far, float wide) {
    const float3 h = normalize(heart), d = way - h;
    const float off = sqrt(dot(d.xy, d.xy) + 1.7 * d.z * d.z) / wide;
    return lerp(far, near, 1.0 / (1.0 + off * off * (0.6 + 0.8 * off * off)));
}

// The solution. Where copper has gone into it, it is blue: evenly a little, and more on the ground, for it is heavy. It takes the
// red out of what lies behind it, and what is far away in it goes over into `deep`. Far out it is dim, and there the ground ends.
struct Solution : IAlongRay {
    struct Params {
        [Color] float3 deep;
        float light, even, pool, high;
        float3 heart;
        [Color] float3 near, far;
        float wide, dim;
    };
    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray, 48);
        for (int i = 0; i < 48 && m.goes; ++i) {
            const float3 at = m.place + float3(0.0, 0.0, 8.0);
            const float c = p.even + p.pool * exp(-max(at.z, 0.0) / p.high);
            const float mist = p.dim * smoothstep(5.0, 22.0, length(at.xy)) * exp(-max(at.z, 0.0) / 1.1);
            m.add(c * p.light * p.deep * kTakes + mist * lightBehind(normalize(at), p.heart, p.near, p.far, p.wide), c * kTakes + mist);
        }
        return m.along;
    }
};

// The copper as it leaves the wire: threads and veils of blue that sink from the branches and are drawn long as they do.
struct Streams : IAlongRay {
    struct Params {
        [Color] float3 blue;
        float light, thick;
        float reach;           // how far from `heart` the copper has set out by now
        float sunk;            // how far the streams have sunk
        float3 heart;
        float fine;            // how small they are
        float3 halves;
    };
    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray, 110);
        for (int i = 0; i < 110 && m.goes; ++i) {
            const float3 at = m.place, off = at / p.halves;
            const float round = smoothstep(1.0, 0.2, length(off.xy)), high = smoothstep(1.0, 0.72, off.z) * smoothstep(-1.0, -0.3, off.z);
            const float come = smoothstep(p.reach, 0.6 * p.reach, length(at - p.heart)), inside = round * high * come;
            float c = 0.0;
            if (inside > 0.001) {
                const float w = m.width * p.fine;
                const float3 q = p.fine * float3(at.xy, 0.16 * (at.z + p.sunk));
                const float2 bend = float2(noise(seed + 1, 0.8 * q, 0.8 * w, 2), noise(seed + 2, 0.8 * q, 0.8 * w, 2)) - 0.5;
                const float a = noise(seed, 1.5 * float3(q.xy + 1.6 * bend, 1.3 * q.z), 1.5 * w, 3) - 0.5;
                const float veil = smoothstep(0.42, 0.68, noise(seed + 5, 0.8 * q, 0.8 * w, 2));
                c = p.thick * inside * veil * (exp(-a * a / 0.0008) + 0.05);
            }
            m.add(c * p.light * p.blue, c * kTakes);
        }
        return m.along;
    }
};

// What stands behind everything.
struct Backdrop : ISurfaceMaterial {
    struct Params {
        float3 heart;
        [Color] float3 near, far;
        float wide;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        return metalRough(float3(0.0), 0.0, 1.0).emitting(lightBehind(normalize(at.own), p.heart, p.near, p.far, p.wide));
    }
};

// The lens of a camera that stands this near: sharp about one place of the picture and softer away from it. Two rounds, a wide disc
// of places and a small one that closes its gaps; what is sharp doesn't spill into what isn't.
struct Lens : IFramePasses {
    struct Params {
        float2 sharp;               // where, in the frame's units
        float clear, soft, widest;  // sharp as far as `clear`, `widest` round each point from `soft` on
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 2; }
    static float spread(Params p, float2 at) { return p.widest * smoothstep(p.clear, p.soft, length(at - p.sharp)); }

    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float own = spread(p, at.position), round = pass.first ? own : 0.24 * own;
        if (round < 0.6 * at.step) return before.load(at.pixel);
        const float2 toUv = float2(1.0, -1.0) / (float2(before.extent) * at.step);
        const int n = pass.first ? 56 : 16;
        float4 sum = 0.0;
        float all = 0.0;
        for (int i = 0; i < n && i < 56; ++i) {
            const float r = round * sqrt((float(i) + 0.5) / float(n)), a = 2.399963 * float(i);
            const float2 off = r * float2(cos(a), sin(a));
            const float weight = 0.02 + smoothstep(0.5 * r, r, spread(p, at.position + off));
            sum += weight * before.sample(p.smooth, at.uv + off * toUv);
            all += weight;
        }
        return sum / all;
    }
};
