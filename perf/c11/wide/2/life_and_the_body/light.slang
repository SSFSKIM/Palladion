import palladion.space;
import palladion.shader;

// The light that falls out of the star into cloudy water. Its own z is the star's axis, 0 at the giant's middle less `below`; the box
// lies round it. A place is looked back from towards the light: where its line crosses the plane of the opening, is there a petal?
struct Beam : IAlongRay {
    struct Params {
        [Color] float3 near;
        [Color] float3 far;
        float gain, tip, front, drift, middle;  // tip: how far out the petals' points stand, 0 shut, 1 at the hinges
        float4 first, second, third;            // what stands in the light, place and radius, throws a shadow through it
    };

    static const float kFrom = -2.6, kPlane = 1.75, kHinge = 1.93;

    static float shaded(float3 at, float3 q, float4 thing) {
        const float s = (thing.z - kFrom) / (kPlane - kFrom);
        const float2 there = thing.xy / s;
        const float away = length(q.xy - there) * s;
        const float behind = smoothstep(thing.z - 0.1, thing.z + 0.3, at.z);
        const float soft = 0.12 + 0.10 * max(at.z - thing.z, 0.0);
        return 1.0 - 0.85 * behind * (1.0 - smoothstep(thing.w - soft, thing.w + soft, away));
    }

    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray, 72);
        for (int i = 0; i < 72 && m.goes; ++i) {
            const float3 at = m.place + float3(0.0, 0.0, p.middle);
            const float s = max((at.z - kFrom) / (kPlane - kFrom), 0.05);
            const float2 q = at.xy / (s * kHinge);
            // the petals: five wedges whose points draw back from the middle
            const float turn = 6.2831853 / 5.0;
            float a = atan2(q.y, q.x) - 1.5707963;
            a = a - turn * round((a - 0.5 * turn) / turn) - 0.5 * turn;
            const float r = length(q);
            const float along = r * cos(a), across = r * abs(sin(a));
            const float soft = 0.05 + 0.030 * max(at.z - kPlane, 0.0);
            const float gone = clamp(p.tip, 0.0, 1.0);
            const float petal = across - 0.7265 * (along - gone) / max(1.0 - gone, 0.04);
            float open = smoothstep(-0.2 * soft, soft, petal) * (1.0 - smoothstep(0.62, 1.0 + 2.5 * soft, along));
            open *= smoothstep(kPlane - 0.4, kPlane + 1.6, at.z);
            // shafts that run out from the light, few and clear, and slow clouds
            const float wide = m.width / (s * kHinge);
            const float2 way = q + 0.04 * float2(sin(0.5 * p.drift), cos(0.4 * p.drift));
            const float shaft = smoothstep(0.50, 0.72, noise(seed, float3(4.2 * way, 0.10 * p.drift), 4.2 * wide, 2));
            const float cloud = noise(seed + 1u, 0.55 * at + float3(0.0, 0.0, -0.5 * p.drift), 0.55 * m.width, 3);
            const float ahead = 1.0 - smoothstep(p.front - 1.5, p.front, at.z);
            const float past = max(at.z - kPlane, 0.0);
            float sent = open * ahead * exp(-0.36 * past - 1.1 * r * r) * (0.16 + 1.5 * shaft) * (0.3 + 1.2 * cloud) / (0.35 + 0.65 * s);
            sent *= shaded(at, float3(at.xy / s, 0.0), p.first) * shaded(at, float3(at.xy / s, 0.0), p.second) * shaded(at, float3(at.xy / s, 0.0), p.third);
            const float3 colour = lerp(p.near, p.far, saturate(past / 6.0));
            m.add(p.gain * (1.0 + 2.5 * (1.0 - gone)) * sent * colour, 0.0);
        }
        return m.along;
    }
};

// What the thread is wound on: hot in veins, dark between.
struct Ember : ISurfaceMaterial {
    struct Params { [Color] float3 low; [Color] float3 high; float burn, drift; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float w = max(length(at.ownX), length(at.ownY));
        const float3 bend = float3(noise(3u, 2.0 * at.own, 2.0 * w, 2), noise(4u, 2.0 * at.own, 2.0 * w, 2), noise(5u, 2.0 * at.own, 2.0 * w, 2));
        const float n = noise(7u, 4.0 * at.own + 2.5 * bend + float3(0.0, 0.0, 0.12 * p.drift), 6.0 * w, 5);
        const float vein = pow(saturate(1.0 - 5.0 * abs(n - 0.5)), 2.0);
        const float3 light = lerp(p.low, p.high, vein) * (0.10 + 2.6 * vein * vein + 0.4 * smoothstep(0.45, 0.75, n));
        return metalRough(float3(0.02, 0.006, 0.004), 0.0, 0.7).emitting(light * (p.burn * 2.4 + 0.02));
    }
};

struct Hot : ISurfaceMaterial {
    struct Params { [Color] float3 light; float burn; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) { return metalRough(float3(0.0, 0.0, 0.0), 0.0, 0.9).emitting(p.light * p.burn); }
};

// The water behind everything: a light patch of it, uneven, that things stand dark against.
struct Murk : IAlongRay {
    struct Params { [Color] float3 light; [Color] float3 deep; float gain, drift; };
    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray, 24);
        for (int i = 0; i < 24 && m.goes; ++i) {
            const float3 e = m.place / float3(15.0, 5.0, 10.0);
            const float body = max(1.0 - dot(e, e), 0.0);
            const float cloud = noise(seed, 0.16 * m.place + float3(0.05 * p.drift, 0.0, 0.03 * p.drift), 0.16 * m.width, 4);
            const float d = body * body * (0.25 + 1.5 * cloud);
            m.add(p.gain * d * lerp(p.deep, p.light, saturate(1.6 * cloud * body)), 0.0);
        }
        return m.along;
    }
};
