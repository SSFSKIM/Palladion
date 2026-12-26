// The candle room's surfaces for shot2_engine.py. The lamps that light her alone, the light inside skin and wax, hair and the wet
// eye are worked out here from the lamps' places, because the engine has no word for any of them; it casts no shadow of these.
import palladion.shader;

float3 unit(float3 v) { return v * rsqrt(max(dot(v, v), 1e-20)); }
float ramp01(float a, float b, float x) { return saturate((x - a) / (b - a)); }
float lattice(float3 p, uint n) {
    const float3 i = floor(p), f = p - i, u = f * f * (3.0 - 2.0 * f); const int3 k = int3(i); float r = 0.0;
    for (int c = 0; c < 8; ++c) { const int3 o = int3(c & 1, c >> 1 & 1, c >> 2 & 1); const float3 w = select(o == 1, u, 1.0 - u); r += w.x * w.y * w.z * random(7u, n, k + o); }
    return r;
}
float cloudy(float3 p) { float s = 0.0, a = 1.0, n = 0.0; for (int i = 0; i < 5; ++i) { s += a * lattice(p * float(1 << i), uint(i)); n += a; a *= 0.6; } return 0.5 + (s / n - 0.5) * 1.35; }
static const float kPi = 3.14159265;

// A lamp of hers: at, aim (w: 0 a panel, else the cosine at the cone's edge), light (candela along the aim; w: how soft).
struct HerLamp {
    float4 at, aim, light;
    float3 power(float3 position, out float3 l) {
        const float3 to = at.xyz - position; const float d2 = max(dot(to, to), 1e-6); l = to / sqrt(d2);
        const float c = -dot(l, aim.xyz); const float shape = aim.w == 0.0 ? saturate(c) : smoothstep(aim.w, lerp(aim.w, 1.0, 0.7), c);
        return light.rgb * shape / d2;
    }
};
float gloss(float3 n, float3 v, float3 l, float rough) {
    const float3 h = unit(l + v); const float a = max(rough * rough, 0.002), a2 = a * a, nh = saturate(dot(n, h)), nl = saturate(dot(n, l)), nv = max(dot(n, v), 0.05), q = nh * nh * (a2 - 1.0) + 1.0;
    const float g = 0.5 / max(nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2), 1e-3);
    return a2 / (kPi * max(q * q, 1e-9)) * g * nl;
}
#define HERS float4 her_at[4]; float4 her_aim[4]; float4 her_light[4]; float3 candle, candleLight; float4 skull;
// her own head in the way of a lamp: a ball, the one shadow these lamps throw
float clear(float4 skull, float3 from, float3 l) { const float3 c = skull.xyz - from; const float along = dot(c, l); return along < 0.02 ? 1.0 : smoothstep(skull.w * 0.75, skull.w * 1.25, length(c - l * along)); }
float3 wrapped(float ndl, float3 w) { return max((ndl + w) / ((1.0 + w) * (1.0 + w)), 0.0); }

struct Skin : ISurfaceMaterial {
    struct Params { HERS [Color] Tex2D look; Tex2D rough, bent; Sampler smooth; float2 slide; float across, bump, inside; float3 gain; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float2 wide = float2(p.across, 1.0), uv = (at.uv - p.slide) * wide, dx = at.uvX * wide, dy = at.uvY * wide; const float3 base = p.look.SampleGrad(p.smooth, uv, dx, dy).rgb * p.gain; const float rough = clamp(p.rough.SampleGrad(p.smooth, uv, dx, dy).r, 0.2, 1.0);
        const SpreadNormal b = at.tangentNormal(p.bent.SampleGrad(p.smooth, uv, dx, dy).xyz * 2.0 - 1.0, p.bump); const float3 n = unit(b.direction), g = at.normal, v = at.toEye;
        const float3 w = float3(0.42, 0.14, 0.07) * p.inside; float3 light = 0.0;
        for (int i = 0; i < 4; ++i) {
            HerLamp q; q.at = p.her_at[i]; q.aim = p.her_aim[i]; q.light = p.her_light[i]; float3 l; float3 e = q.power(at.position, l); if (i == 1) e *= clear(p.skull, at.position, l);
            light += e * (base / kPi * wrapped(dot(unit(lerp(n, g, 0.5)), l), w + q.light.w) + (0.028 + 0.6 * pow(1.0 - saturate(dot(g, v)), 5.0) * 0.3) * gloss(n, v, l, max(rough, q.light.w)));
        }
        // the candle's light goes a little way round every edge, red the farthest: what lambert leaves out
        const float3 to = p.candle - at.position; const float d2 = max(dot(to, to), 1e-6); const float3 l = to / sqrt(d2); const float ndl = dot(g, l);
        light += p.candleLight / d2 * base / kPi * max(wrapped(ndl, w) - max(ndl, 0.0) * lerp(1.0, 0.8, saturate(p.inside)), 0.0) * 0.55;
        light += p.candleLight / d2 * 0.020 * (0.35 * gloss(unit(lerp(n, g, 0.6)), v, l, 0.30) + gloss(g, v, l, 0.55));                    // the thin wet coat of skin
        return metalRough(base, 0.0, rough).emitting(light).withNormal(n, b.spread).occluded(0.5);
    }
};

// An eye: the painted iris, and over it a wet round skin that mirrors the flame, the lit brass and the window.
struct Eye : ISurfaceMaterial {
    struct Params { HERS [Color] Tex2D look; Sampler smooth; float4 middle[2]; float4 gaze[2]; float4 bulge[2]; float4 card[2]; float4 cardX[2]; float4 cardY[2]; float4 cardLight[2]; float3 flameLight; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const int k = distance(at.position, p.middle[0].xyz) < distance(at.position, p.middle[1].xyz) ? 0 : 1; const float r = p.middle[k].w; const float3 g = unit(p.gaze[k].xyz), v = at.toEye;
        const float3 out_ = unit(at.position - p.middle[k].xyz); const float across = dot(out_, g), iris = smoothstep(0.80, 0.86, across);
        const float3 n = unit(lerp(out_, unit(p.bulge[k].xyz + 0.0 * g - at.position) * -1.0, iris));         // the clear bulge before the iris is a smaller ball
        // seen through the bulge the iris lies deeper: look it up a little way along the bent ray
        const float3 base = at.sample(p.look, p.smooth).rgb; const float rim = 1.0 - 0.55 * smoothstep(0.80, 0.835, across) * (1.0 - smoothstep(0.84, 0.90, across));
        const float shade = lerp(1.0, 0.45, smoothstep(0.15, 0.75, dot(out_, float3(0, 0, 1))));                          // the upper lid's shadow
        const float3 m = reflect(-v, n); const float f = 0.025 + 0.975 * pow(1.0 - saturate(dot(n, v)), 5.0); float3 light = 0.0;
        for (int j = 0; j < 2; ++j) {                                                                                      // the lamps that a wet eye mirrors: the warm card, the lit brass
            const float3 cx = p.cardX[j].xyz, cy = p.cardY[j].xyz, nc = unit(cross(cx * 64.0, cy * 64.0)); const float dn = dot(m, nc); if (abs(dn) < 1e-3) continue;
            const float t = dot(p.card[j].xyz - at.position, nc) / dn; const float3 q = at.position + m * t - p.card[j].xyz; const float2 c = float2(dot(q, cx) / max(dot(cx, cx), 1e-12), dot(q, cy) / max(dot(cy, cy), 1e-12));
            if (t > 0.0) light += p.cardLight[j].rgb * (1.0 - smoothstep(0.85, 1.1, p.card[j].w > 0.5 ? max(abs(c.x), abs(c.y)) : length(c)));
        }
        light += float3(0.22, 0.14, 0.08) * smoothstep(0.1, -0.55, m.z);                                                   // sleeves, brass and hands below her
        const float3 a = p.candle - at.position; const float t2 = dot(a, m); if (t2 > 0.0) { const float3 q = a - m * t2; const float2 c = float2(length(q - float3(0, 0, q.z)) / 0.0055, q.z / 0.020); light += p.flameLight * (1.0 - smoothstep(0.7, 1.2, length(c))); }
        light *= f; for (int i = 0; i < 4; ++i) { HerLamp q; q.at = p.her_at[i]; q.aim = p.her_aim[i]; q.light = p.her_light[i]; float3 l; const float3 e = q.power(at.position, l); light += e * base * shade / kPi * wrapped(dot(n, l), 0.25); }
        return metalRough(base * rim * shade, 0.0, 0.5).emitting(light * 1.0).withNormal(out_, 0.0).occluded(shade);
    }
};

// Hair as round strands: lit by the engine's lamps as thin rods, and here by her own, with the two glints of a fibre.
struct Strand : ISurfaceMaterial {
    struct Params { HERS float3 base, sheen; float rough, amount, head, bare; float3 middle; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float luck = at.uv.x; const float3 base = p.base * lerp(0.6, 1.5, luck); const float3 v = at.toEye, big = unit(at.position - p.middle);
        // the strand's way: where v alone rises, in the triangle's own plane (u is one number for a whole strand, so uv has no inverse here)
        const float3 px = at.positionX * 4096.0, py = at.positionY * 4096.0; const float ee = dot(px, px), ff = dot(px, py), gg = dot(py, py); float3 t = px * (gg * at.uvX.y - ff * at.uvY.y) + py * (ee * at.uvY.y - ff * at.uvX.y); const float tl = dot(t, t); t = tl > 1e-30 ? t / sqrt(tl) : float3(0, 0, 1);
        float3 light = 0.0;
        for (int i = 0; i < 5; ++i) {
            float3 l, e;
            if (i < 4) { HerLamp q; q.at = p.her_at[i]; q.aim = p.her_aim[i]; q.light = p.her_light[i]; e = q.power(at.position, l); }
            else { const float3 to = p.candle - at.position; const float d2 = max(dot(to, to), 1e-6); l = to / sqrt(d2); e = p.candleLight / d2 * 0.4; }
            const float3 h = unit(l + v); const float th = dot(t, h) + (luck - 0.5) * 0.16, tl_ = dot(t, l); const float round_ = i == 1 ? saturate(0.55 + dot(big, l) * 1.4) * 1.7 : i == 4 ? saturate(0.35 + dot(big, l) * 1.2) : smoothstep(0.0, 0.8, dot(big, l)) * 0.6; const float a = sqrt(saturate(1.0 - th * th));
            light += e * round_ * p.amount * (pow(a, 120.0) * 0.16 * p.sheen + pow(sqrt(saturate(1.0 - (th + 0.12) * (th + 0.12))), 40.0) * base * 2.5 + sqrt(saturate(1.0 - tl_ * tl_)) * base * 0.32);
        }
        return metalRough(base * p.bare, 1.0, p.rough).emitting(light).occluded(0.4);        // as a metal of its own dark colour: the only way to be rid of a white gloss
    }
};
struct Cloth : ISurfaceMaterial {                                      // linen, leather, scarf: a picture laid many times, and her own lamps
    struct Params { HERS [Color] Tex2D look; Tex2D bent; Sampler smooth; float3 tint, plain; float times, bump, mixed, rough, wrap; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float2 uv = at.uv * p.times; const float3 base = lerp(p.plain, p.look.SampleGrad(p.smooth, uv, at.uvX * p.times, at.uvY * p.times).rgb * p.tint, p.mixed);
        const SpreadNormal b = at.tangentNormal(p.bent.SampleGrad(p.smooth, uv, at.uvX * p.times, at.uvY * p.times).xyz * 2.0 - 1.0, p.bump); const float3 n = unit(b.direction); float3 light = 0.0;
        for (int i = 0; i < 4; ++i) { HerLamp q; q.at = p.her_at[i]; q.aim = p.her_aim[i]; q.light = p.her_light[i]; float3 l; const float3 e = q.power(at.position, l); light += e * base / kPi * wrapped(dot(n, l), p.wrap + q.light.w); }
        { const float3 to = p.candle - at.position; const float d2 = max(dot(to, to), 1e-6); const float ndl = dot(n, to / sqrt(d2)); light += p.candleLight / d2 * base / kPi * max(wrapped(ndl, p.wrap) - max(ndl, 0.0), 0.0) * 0.7; }
        return metalRough(base, 0.0, p.rough).emitting(light).withNormal(n, b.spread);
    }
};
struct Boxed : ISurfaceMaterial {                                      // wood and plaster without u and v: the picture from the side the face looks to
    struct Params { [Color] Tex2D look; Tex2D orm, bent; Sampler smooth; float3 tint; float scale, bump, gloss, open; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 a = abs(at.flatNormal), q = at.position * p.scale, qx = at.positionX * p.scale, qy = at.positionY * p.scale; const int k = a.z > a.x && a.z > a.y ? 2 : a.x > a.y ? 0 : 1;
        const float2 uv = k == 2 ? q.xy : k == 0 ? q.yz : q.xz, dx = k == 2 ? qx.xy : k == 0 ? qx.yz : qx.xz, dy = k == 2 ? qy.xy : k == 0 ? qy.yz : qy.xz;
        const float3 b = p.bent.SampleGrad(p.smooth, uv, dx, dy).xyz * 2.0 - 1.0; const float3 u = k == 0 ? float3(0, 1, 0) : float3(1, 0, 0), w = k == 2 ? float3(0, -1, 0) : float3(0, 0, -1);
        return metalRough(p.look.SampleGrad(p.smooth, uv, dx, dy).rgb * p.tint, 0.0, p.orm.SampleGrad(p.smooth, uv, dx, dy).r * p.gloss).withNormal(unit(at.normal + (u * b.x + w * b.y) * p.bump), 0.0).occluded(p.open);
    }
};
struct Library : ISurfaceMaterial {
    struct Params { [Color] Tex2D look; Tex2D orm, bent; Sampler smooth; float open; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) { const float4 o = at.sample(p.orm, p.smooth); const SpreadNormal n = at.tangentNormal(at.sample(p.bent, p.smooth).xyz * 2.0 - 1.0); return metalRough(at.sample(p.look, p.smooth).rgb, o.g, max(o.r, 0.08)).withNormal(n).occluded(p.open); }
};
struct Brass : ISurfaceMaterial {                                      // spun and handled brass: worn bright, stained dark; `size` is its noise in a unit of the scene
    struct Params { float3 base, stain; float rough, tarnish, size, open, inner, flare; float3 candle, candleLight, heart; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 q = at.position * p.size; const float n = cloudy(q * 9.0), f = cloudy(q * 70.0 + 5.0), s = cloudy(q * float3(26, 26, 7.8) + 9.0);
        const float3 c = lerp(p.base, p.stain, ramp01(0.62, 0.95, n + 0.35 * s) * p.tarnish), r = reflect(-at.toEye, at.normal);
        // what it mirrors, by hand: lit brass below (inside the case), a dark table and room, a cold window to the left behind
        const float odd = lerp(0.12, 2.0, smoothstep(0.38, 0.66, cloudy(r * 1.7 + at.position * 9.0 + 7.0)));
        const float2 in_ = p.heart.xy - at.position.xy; const float wall = at.position.z < p.heart.z && length(in_) < 0.106 ? smoothstep(0.0, 0.03, dot(at.normal.xy, in_)) : 0.0;     // the case's own inside glows all round
        const float warm = max(p.inner * smoothstep(0.35, -0.75, r.z), at.position.z < p.heart.z && length(in_) < 0.106 ? 0.36 + 0.2 * wall : 0.0);
        const float3 seen = float3(0.007, 0.0035, 0.0018) + warm * lerp(0.35, 1.0, saturate(odd)) * odd * float3(0.34, 0.085, 0.012) + float3(0.007, 0.015, 0.036) * (1.0 - saturate(2.0 * warm)) * smoothstep(0.1, 0.7, dot(r, float3(-0.62, 0.72, 0.30)));
        const float3 to = p.candle - at.position; const float d2 = max(dot(to, to), 1e-5); const float3 flare = p.candleLight / d2 * p.flare * (gloss(at.normal, at.toEye, to / sqrt(d2), 0.30) + 0.5 * gloss(at.normal, at.toEye, to / sqrt(d2), 0.55));    // the flame's own body, a wide soft light the lamp in it is not
        return metalRough(c, 1.0, clamp(lerp(p.rough * 0.7, p.rough * 1.9, ramp01(0.3, 0.75, n)) + lerp(-0.03, 0.10, ramp01(0.4, 0.8, f)), 0.05, 1.0)).emitting(c * (seen + flare)).occluded(p.open);
    }
};
struct Plain : ISurfaceMaterial {
    struct Params { float3 base, light; float metal, rough; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.base, p.metal, p.rough).emitting(p.light); }
};
struct Wax : ISurfaceMaterial {                                        // light that went in at the flame's foot and comes out all down the candle, whiter near it
    struct Params { float3 base; float foot, top, power; float3 flame; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float h = ramp01(p.foot, p.top, at.position.z), down = max(p.top - at.position.z, 0.0), edge = saturate(dot(at.normal, at.toEye));
        const float3 deep = float3(1.0, 0.33, 0.035) * (0.16 + pow(h, 1.4)) * 1.1 + float3(1.0, 0.56, 0.13) * exp(-down / 0.024) * 3.4;
        return metalRough(p.base, 0.0, 0.32).emitting(deep * p.power * lerp(0.72, 1.0, edge));
    }
};
struct Night : ISurfaceMaterial {
    struct Params { float power; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float h = ramp01(-1.0, 7.0, at.position.z); float3 c = h < 0.4 ? lerp(float3(0.050, 0.105, 0.23), float3(0.026, 0.062, 0.165), h / 0.4) : lerp(float3(0.026, 0.062, 0.165), float3(0.012, 0.030, 0.095), (h - 0.4) / 0.6);
        c = lerp(c, float3(0.115, 0.185, 0.33), ramp01(0.48, 0.72, cloudy(at.position * float3(0.32, 0.32, 0.70))) * 0.8); return metalRough(0.0, 0.0, 1.0).emitting(c * p.power);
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
        for (int i = 1; i < 180; ++i) {
            const float r = R * sqrt((float(i) + 0.5) / 180.0), a = turn + 2.39996323 * float(i); const int2 d = int2(round(r * float2(cos(a), sin(a)))); const float there = radius(p, (float2(at.pixel + d) + 0.5) / float2(at.extent), h);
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
