// The storm's surfaces and finish, for shot1_engine.py. Every material is ours, because the air (haze by distance and height) and
// the light through the wave are said per point, and the engine has no word for either.
import palladion.shader;

float ramp01(float a, float b, float x) { return saturate((x - a) / (b - a)); }
float3 ramp5(float x, float4 a, float4 b, float4 c, float4 d, float4 e) {   // rgb at w
    float3 o = a.rgb;
    o = lerp(o, b.rgb, ramp01(a.w, b.w, x)); o = lerp(o, c.rgb, ramp01(b.w, c.w, x)); o = lerp(o, d.rgb, ramp01(c.w, d.w, x)); return lerp(o, e.rgb, ramp01(d.w, e.w, x));
}
float lattice(float3 p, uint n) {
    const float3 i = floor(p), f = p - i, u = f * f * (3.0 - 2.0 * f); const int3 k = int3(i);
    float r = 0.0;
    for (int c = 0; c < 8; ++c) { const int3 o = int3(c & 1, c >> 1 & 1, c >> 2 & 1); const float3 w = select(o == 1, u, 1.0 - u); r += w.x * w.y * w.z * random(7u, n, k + o); }
    return r;
}
float cloudy(float3 p) { float s = 0.0, a = 1.0, n = 0.0; for (int i = 0; i < 5; ++i) { s += a * lattice(p * float(1 << i), uint(i)); n += a; a *= 0.55; } return 0.5 + (s / n - 0.5) * 1.35; }

// What all the shot's surfaces share.
struct Air {
    float3 eye; float ship;          // the camera, and how far behind it the haze begins to stand
    float middle, veil;              // the azimuth of the paler patch, the light of the haze now (flashes in it)
    float wind, amount;
    float3 mixed(float3 position, out float k) {
        const float3 to = position - eye; const float d = length(to);
        const float n = cloudy(position * 0.018);
        const float low = min(exp((-18.0 - position.z) / 13.0), 1.6), sigma = (0.00085 + 0.0032 * low * lerp(0.1, 1.7, ramp01(0.32, 0.72, n))) * amount;
        k = 1.0 - exp(-(max(d - 60.0, 0.0) * 0.06 + max(d - ship, 0.0)) * sigma);
        const float x = (wind - atan2(to.y, to.x) - middle) / 0.125;
        return lerp(float3(0.016, 0.034, 0.038), float3(0.150, 0.245, 0.220), exp(-x * x)) * veil;
    }
    Material over(MaterialPoint at, float3 base, float metal, float rough, float3 light, float3 n, float spread) {
        float k; const float3 c = mixed(at.position, k);
        return metalRough(base * (1.0 - k), metal * (1.0 - k), lerp(rough, 1.0, k)).emitting(light * (1.0 - k) + c * k).withNormal(n, spread);
    }
};

// The painted sky by direction, as the target's world has it: the still plate and the two flashes, each in light.
struct Sky {
    Tex2D still, inside, behind;
    float3 tops, flashes;            // what 1 means in each plate; what the flashes are worth now, and a drift
    float wind;
    float3 plate(Tex2D t, Sampler s, float2 uv, float2 dx, float2 dy, float top) { const float3 c = nonuniform(t).SampleGrad(nonuniform(s), uv, dx, dy).rgb; return c * c * top; }
    float3 light(float3 dir, float blur, Sampler s) {
        float da = wind - atan2(dir.y, dir.x); da -= 6.2831853 * floor(da / 6.2831853 + 0.5);
        const float el = asin(clamp(dir.z, -1.0, 1.0)), u = da / 1.1170107 + 0.47, h = el / 0.6283185 + 0.02;
        const float side = ramp01(0.5, 1.0, abs(u - 0.5)); const float2 uv = float2(u - flashes.z, 1.0 - h), dx = float2(blur / 1.117, 0), dy = float2(0, blur / 0.628);
        float3 c = lerp(plate(still, s, uv, dx, dy, tops.x), float3(0.042, 0.068, 0.076), side) * 0.72;
        c += lerp(plate(inside, s, uv, dx, dy, tops.y), 0.0, side) * float3(1.05, 0.95, 1.1) * flashes.x * 9.0;
        c += lerp(plate(behind, s, uv, dx, dy, tops.z), 0.0, side) * float3(0.95, 1.0, 1.08) * flashes.y * 3.0;
        return c * lerp(1.0, 0.85, ramp01(0.9, 1.5, h)) * ramp01(-0.06, 0.0, el);
    }
};

// Params may hold no struct of ours, so the shared values are written out in each by a macro and put together again.
#define AIR float3 air_eye; float air_ship, air_middle, air_veil, air_wind, air_amount;
#define SKY Tex2D sky_still, sky_inside, sky_behind; float3 sky_tops, sky_flashes; float sky_wind;
#define THE_AIR(p) Air air; air.eye = p.air_eye; air.ship = p.air_ship; air.middle = p.air_middle; air.veil = p.air_veil; air.wind = p.air_wind; air.amount = p.air_amount;
#define THE_SKY(p) Sky sky; sky.still = p.sky_still; sky.inside = p.sky_inside; sky.behind = p.sky_behind; sky.tops = p.sky_tops; sky.flashes = p.sky_flashes; sky.wind = p.sky_wind;

struct Dome : ISurfaceMaterial {
    struct Params { SKY float3 eye; Sampler smooth; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        THE_SKY(p) const float3 d = normalize(at.position - p.eye);
        return metalRough(0.0, 0.0, 1.0).emitting(sky.light(d, 0.0008, p.smooth));
    }
};

struct Water : ISurfaceMaterial {
    struct Params {
        AIR SKY Tex2D grown; Sampler smooth;     // grown: foam, milky water, thinness, threads, on the sheet's own grid
        float3 glow; float through, mirror, rough, lift;     // where the light behind the wave stands, how strong it is now
        float2 cells; float3 lamp, lampLight; float open;
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        THE_AIR(p) THE_SKY(p) const float2 e = 1.0 / p.cells, uv = at.uv * (1.0 - e) + 0.5 * e; const float4 g = p.grown.SampleGrad(p.smooth, uv, at.uvX, at.uvY); const float foam = g.r, milk = g.g, thin = g.b, lace = g.a;
        const float3 view = -at.toEye;
        // threads and foam stand up a little: the normal from the picture's own slope
        const float hu = dot(p.grown.SampleLevel(p.smooth, uv + float2(e.x, 0), 0.0) - p.grown.SampleLevel(p.smooth, uv - float2(e.x, 0), 0.0), float4(1, 0, 0, 1));
        const float hv = dot(p.grown.SampleLevel(p.smooth, uv + float2(0, e.y), 0.0) - p.grown.SampleLevel(p.smooth, uv - float2(0, e.y), 0.0), float4(1, 0, 0, 1));
        const float det = at.uvX.x * at.uvY.y - at.uvX.y * at.uvY.x; float3 n = at.normal;
        if (abs(det) > 1e-14) {
            const float3 tu = (at.positionX * at.uvY.y - at.positionY * at.uvX.y) / det * e.x, tv = (at.positionY * at.uvX.x - at.positionX * at.uvY.x) / det * e.y;     // one cell's step in the scene
            const float3 r1 = cross(tv, at.normal), r2 = cross(at.normal, tu); const float a = dot(tu, r1), s = a < 0.0 ? -1.0 : 1.0;
            const float3 slope = s * (r1 * hu + r2 * hv) * 0.5 * p.lift;
            n = normalize(abs(a) * at.normal - slope * foam);
        }
        const float facing = saturate(dot(at.normal, at.toEye));
        const float3 water = lerp(float3(0.0016, 0.0085, 0.0105), float3(0.040, 0.088, 0.086), pow(milk, 1.3));
        const float3 white = lerp(float3(0.22, 0.32, 0.32), float3(0.86, 0.92, 0.92), ramp01(0.10, 0.75, lace));
        // light come through the thin top
        const float3 come = ramp5(thin, float4(0, 0, 0, 0), float4(0.003, 0.011, 0.011, 0.18), float4(0.014, 0.056, 0.048, 0.45), float4(0.080, 0.215, 0.168, 0.75), float4(0.36, 0.70, 0.53, 1));
        const float3 lit = pow(thin, 0.6) * lerp(float3(0.07, 0.16, 0.13), float3(0.36, 0.50, 0.45), lace);
        float3 light = lerp(come, lit, foam) * p.through * lerp(0.26, 1.0, ramp01(0.940, 0.9985, dot(view, p.glow)));
        // the painted sky in the water
        const float3 r = reflect(view, at.normal); const float spread = length(at.normalX) + length(at.normalY);
        const float fresnel = 0.02 + 0.98 * pow(1.0 - facing, 5.0), dull = saturate(1.0 - 0.85 * thin) * (1.0 - foam);
        light += p.mirror * fresnel * dull * float3(1.0, 0.92, 0.80) * (sky.light(normalize(r + float3(0, 0, 0.03)), 0.085 + 0.35 * spread, p.smooth) * smoothstep(0.10 + 0.32 * saturate(2.0 * dot(r, p.glow)), 0.52 + 0.30 * saturate(2.0 * dot(r, p.glow)), r.z) + 0.001);
        // the lantern's own spark in it
        const float3 to = p.lamp - at.position; const float far = length(to); const float3 l = to / far, hv2 = normalize(l + at.toEye); const float nh = saturate(dot(at.normal, hv2)), a2 = pow(0.085, 4.0) + 0.002 * spread * spread; const float q = nh * nh * (a2 - 1.0) + 1.0;
        light += p.lampLight / (far * far) * (a2 / (3.14159 * q * q)) * 0.25 * (0.02 + 0.98 * pow(1.0 - saturate(dot(at.toEye, hv2)), 5.0)) * dull * saturate(dot(at.normal, l) * 4.0);
        return air.over(at, lerp(water, white, foam), 0.0, lerp(p.rough + 0.55 * thin + 0.25 * milk, 0.85, foam), light, n, 0.0).occluded(lerp(p.open, 1.0, foam));
    }
};

// Wood, rope, canvas aloft: the library's own pictures, soaked.
struct Soaked : ISurfaceMaterial {
    struct Params { AIR [Color] Tex2D look; Tex2D rough, metal, bent; Sampler smooth; float3 wet; float gloss, bump, metals; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        THE_AIR(p) const SpreadNormal n = at.tangentNormal(at.sample(p.bent, p.smooth).xyz * 2.0 - 1.0, p.bump);
        return air.over(at, at.sample(p.look, p.smooth).rgb * p.wet, at.sample(p.metal, p.smooth).r * p.metals, at.sample(p.rough, p.smooth).r * p.gloss, 0.0, normalize(n.direction), n.spread);
    }
};
struct Plain : ISurfaceMaterial {
    struct Params { AIR float3 base, light; float metal, rough; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) { THE_AIR(p) return air.over(at, p.base, p.metal, p.rough, p.light, at.normal, 0.0); }
};
// Wet flax with the light of the glow and of the lantern coming through from behind.
struct Canvas : ISurfaceMaterial {
    struct Params { AIR float3 sun, sunLight, lamp, lampLight, tint; float through, seams; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        THE_AIR(p) const float x = at.uv.x * 11.0, y = 1.0 - at.uv.y; const float seam = lerp(0.55, 1.0, ramp01(0.0, 0.07, abs(frac(x) - 0.5) < 0.5 ? min(frac(x), 1.0 - frac(x)) : 0.0)), reef = lerp(0.6, 1.0, ramp01(0.012, 0.02, abs(y - 0.22)));
        const float st = cloudy(float3(at.uv.x * 11.0, y * 3.5, 3.0));
        const float3 col = lerp(float3(0.20, 0.185, 0.16), float3(0.52, 0.49, 0.43), ramp01(0.2, 0.8, st)) * lerp(1.0, seam * reef, p.seams) * p.tint;
        const float3 to = p.lamp - at.position; const float d2 = dot(to, to); const float3 l = to / sqrt(d2);
        const float3 behind = p.sunLight * saturate(-dot(at.normal, p.sun)) + p.lampLight / d2 * saturate(-dot(at.normal, l));
        return air.over(at, col * 0.55, 0.0, 0.75, behind * col * 1.5 * p.through / 3.14159, at.normal, 0.0);
    }
};

// ---- the finish -----------------------------------------------------------------------------------------------------
// One Gaussian of the glow, drawn small: what is above white, spread `sigma` (in pixels of a frame 1080 high), added `share` times.
struct Glow : IFramePasses, IPassSize {
    struct Params { float sigma, share, above; float3 tint; float white; };
    static float scale(Params p, int2 e) { return max(1.0, clamp(p.sigma, 1.0, 200.0) * float(e.y) / 1080.0 / 3.0); }
    static int passes(Params p, int2 extent, float step) { return 4; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(int2(float2(extent) / scale(p, extent)), int2(8)); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float k = scale(p, frame.extent);
        if (pass.first) {
            float3 s = 0.0; const int2 from = int2(float2(at.pixel) * k), n = int2(clamp(int(ceil(k)), 1, 32));
            for (int y = 0; y < n.y && y < 32; ++y) for (int x = 0; x < n.x && x < 32; ++x) { const float3 c = max(frame.load(from + int2(x, y)).rgb, 0.0); const float m = max(c.r, max(c.g, c.b)); s += p.white > 1.5 ? float3(saturate((m - 0.93) / 0.06)) : p.white > 0.5 ? float3(max(m - max(p.above, 1.0), 0.0)) : c * max(1.0 - p.above / max(m, 1e-6), 0.0); }
            return float4(s / float(n.x * n.y), 1.0);
        }
        if (!pass.last) {
            const int2 d = pass.index == 1 ? int2(1, 0) : int2(0, 1); const float s = clamp(p.sigma, 1.0, 200.0) * float(frame.extent.y) / 1080.0 / k; float3 c = 0.0; float w = 0.0;
            for (int i = -14; i <= 14; ++i) { const float g = exp(-0.5 * float(i * i) / (s * s)); const int2 q = at.pixel + d * i; w += g; if (all(q >= 0) && all(q < before.extent)) c += before.load(q).rgb * g; }
            return float4(c / w, 1.0);
        }
        const float2 q = at.uv * float2(before.extent) - 0.5, f = frac(q); const int2 b = int2(floor(q));
        const float3 g = lerp(lerp(before.load(b).rgb, before.load(b + int2(1, 0)).rgb, f.x), lerp(before.load(b + int2(0, 1)).rgb, before.load(b + 1).rgb, f.x), f.y);
        const float4 c = frame.load(at.pixel); return float4(c.rgb + p.share * p.tint * g, c.a);
    }
};
// The lens: no camera word blurs 3D yet and an effect can't read a pixel's depth, so how far each place of the frame lies out of
// focus comes as a picture that the script worked out from the same arrays: 0.5 sharp, above nearer, below farther.
struct Lens : IFrameFilter {
    struct Params { Tex2D far; Sampler smooth; float4 page; float most; };     // where this frame's picture lies on the sheet; the largest radius in pixels of a frame 1080 high
    static float radius(Params p, float2 uv, float h) { const float2 q = clamp(uv, 0.004, 0.996); return (p.far.SampleLevel(p.smooth, p.page.xy + q * p.page.zw, 0.0).r - 0.5019608) * 2.0 * p.most * h / 1080.0; }
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const float h = float(at.extent.y); const float own = radius(p, at.uv, h); float4 s = frame.load(int2(0)); float w = 1.0; const float R = 1.0 + max(p.most, 0.0) * h / 1080.0; const float turn = 6.2831853 * random(seed, 5, int3(at.pixel, 0));
        for (int i = 1; i < 72; ++i) {
            const float r = R * sqrt((float(i) + 0.5) / 72.0), a = turn + 2.39996323 * float(i); const int2 d = int2(round(r * float2(cos(a), sin(a)))); const float there = radius(p, (float2(at.pixel + d) + 0.5) / float2(at.extent), h);
            // a place spreads over this pixel if its own disc reaches here; what lies farther than we do can't lie over us beyond our own disc
            const float reach = there >= own ? abs(there) : min(abs(there), abs(own)); const float k = smoothstep(r - 0.75, r + 0.75, reach) / max(reach * reach, 1.0);
            s += frame.load(d) * k; w += k;
        }
        const float mine = 1.0 / max(own * own, 1.0); return lerp((s - frame.load(int2(0)) * (1.0 - mine)) / (w - 1.0 + mine), float4(0.0), 0.0);
    }
};
struct Finish : IFrameEffect {
    struct Params { float contrast, saturation, vignette, grain; float3 shadows; float now; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        float3 x = colour.rgb; const float2 q = at.uv - 0.5; const float r2 = (q.x * q.x + q.y * q.y * 0.31640625) / 0.33;
        x *= pow(max(1.0 - p.vignette * pow(r2, 1.2), 0.0), 1.25);
        const float3 luma = float3(0.2126, 0.7152, 0.0722);
        x *= pow(max(dot(x, luma), 1e-6) / 0.18, p.contrast - 1.0); x = dot(x, luma) + p.saturation * (x - dot(x, luma));
        float3 e = encoded(x); const float l = saturate(dot(e, luma)), d = 1.0 - l; e += d * d * d * p.shadows;
        const float3 g = float3(random(seed, 1, int3(at.pixel, int(p.now))), random(seed, 2, int3(at.pixel, int(p.now))), random(seed, 3, int3(at.pixel, int(p.now)))) - 0.5;
        const float m = saturate((e.r + e.g + e.b) / 3.0); e += 0.8 * p.grain * (0.35 + 2.6 * m * (1.0 - m)) * (2.2 * (g.x + g.y + g.z) + 0.9 * g);
        return float4(linear(e), colour.a);
    }
};
