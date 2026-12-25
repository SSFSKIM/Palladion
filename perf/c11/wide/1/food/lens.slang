// The lens, and the last touch on the picture.
import palladion.shader;

struct Lens : IFrameFilter {
    struct Params {
        Tex2D spread;   // tiles of the frame, three moments in each: how wide a point becomes, 0.5 none, above it behind the focus
        Sampler near;
        float moment, most, across, rows, last;
        float3 eye, rightward, upward, backward;
        float focus, opening, scale_, dust, drift;
    };
    static float chance(int k, int which) {
        uint h = uint(k * 7 + which) * 0x9E3779B1u; h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 13;
        return float(h & 0xFFFFu) / 65536.0;
    }
    // Specks of dust in the sunlight, each as wide as the lens makes it, behind what stands before it.
    static float3 specks(Params p, float2 position, float own, float step) {
        const float pixel = p.focus / max(1.0 - own / p.opening, 0.05);  // how far off what is seen here is
        float sum = 0.0;
        for (int k = 0; k < 110; ++k) {
            const float a = 6.2831853 * chance(k, 0), slow = 0.25 + 0.35 * chance(k, 1);
            const float3 at = float3(-5.5 + 11.5 * chance(k, 2), -5.2 + 9.5 * chance(k, 3), 0.4 + 3.6 * chance(k, 4))
                + float3(0.30 * sin(slow * p.drift + a), 0.22 * cos(0.8 * slow * p.drift + 2.0 * a), 0.20 * sin(1.2 * slow * p.drift + 3.0 * a) - 0.05 * p.drift);
            const float3 q = at - p.eye;
            const float deep = max(-dot(q, p.backward), 0.5);
            const float2 seen = float2(dot(q, p.rightward), dot(q, p.upward)) / deep * p.scale_;
            const float size = 0.010 + 0.006 * chance(k, 5), r = size + abs(p.opening * (deep - p.focus) / deep);
            const float disc = 1.0 - smoothstep(r - 0.35 * r - step, r + step, length(position - seen));
            const float twinkle = 0.45 + 0.55 * sin(1.7 * p.drift * (0.5 + chance(k, 6)) + 9.0 * a);
            sum += disc * twinkle * twinkle * (0.3 + 0.7 * chance(k, 1)) * pow(size / r, 1.15) * smoothstep(-0.25, 0.25, pixel - deep);
        }
        return p.dust * 0.70 * sum * float3(1.0, 0.86, 0.62);
    }
    static float one(Params p, float2 uv, float k) {
        const float tile = floor(k / 3.0), column = tile - p.across * floor(tile / p.across), row = floor(tile / p.across);
        const float2 inside = clamp(uv, float2(0.5 / 640.0, 0.5 / 360.0), 1.0 - float2(0.5 / 640.0, 0.5 / 360.0));
        const float4 got = p.spread.SampleLevel(p.near, (float2(column, row) + inside) / float2(p.across, p.rows), 0.0);
        const int channel = int(k - 3.0 * tile + 0.5);
        return channel == 0 ? got.x : channel == 1 ? got.y : got.z;
    }
    static float width(Params p, float2 uv) {
        const float a = clamp(floor(p.moment), 0.0, p.last), b = min(a + 1.0, p.last);
        return (2.0 * lerp(one(p, uv, a), one(p, uv, b), saturate(p.moment - a)) - 1.0) * p.most;
    }
    static float3 opened(float3 c) { return c / (1.12 - min(max(c.r, max(c.g, c.b)), 1.0)); }  // a light keeps its strength as it spreads
    static float3 closed(float3 c) { return 1.12 * c / (1.0 + max(c.r, max(c.g, c.b))); }

    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const float own = width(p, at.uv);
        float4 here = frame.load(int2(0));
        float3 sum = opened(here.rgb);
        float total = 0.02;
        sum *= total;
        const int count = 144;
        const float spin = 0.9 * random(seed, 0, int3(at.pixel, int(floor(2.0 * p.moment))));
        for (int k = 1; k <= count; ++k) {
            const float u = (float(k) - 0.3) / float(count), r = p.most * pow(u, 0.8), share = pow(u, 0.6);  // more of them near the middle, for what is nearly sharp
            const float a = 2.39996323 * float(k) + spin;
            const int2 d = int2(round(r * float2(cos(a), sin(a)) / at.step));
            const float3 c = opened(frame.load(d).rgb);
            const float w = width(p, at.uv + float2(d) * at.step / float2(14.2222222, 8.0));
            const float far = length(float2(d)) * at.step;
            const float reach = w > own ? min(abs(w), 1.6 * abs(own)) : abs(w);  // what lies behind does not spread over what is before it
            const float in_ = smoothstep(far - 0.6 * at.step, far + 0.6 * at.step, reach);
            sum += share * lerp(sum / total, c, in_);
            total += share;
        }
        return float4(closed(sum / total) + specks(p, at.position, own, at.step), here.a);
    }
};

struct Finish : IFramePasses, IPassSize {
    struct Params { [Range(0.0, 4.0)] float radius; float amount; float vignette; float2 middle; Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 c = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) c.rgb *= smoothstep(0.35, 1.0, dot(c.rgb, float3(0.3, 0.5, 0.2)));
            mean += 0.25 * c;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        float3 c = own.rgb + p.amount * mean.rgb * 4.0;
        const float2 q = (at.position - p.middle) / float2(7.11, 4.0);  // the eye is led by where it is lightest
        c *= 1.0 - p.vignette * smoothstep(0.12, 1.9, dot(q, q));
        float3 e = encoded(saturate(c));
        e = lerp(e, e * e * (3.0 - 2.0 * e), 0.18);
        e += 0.012 * (random(seed, 0, int3(at.pixel, 0)) - 0.5);
        return float4(linear(saturate(e)), own.a);
    }
};
