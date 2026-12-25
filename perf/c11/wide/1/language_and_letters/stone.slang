// Stone with signs cut into it: the slab whose sign changes, the blocks of the city, the sky behind them, and the glow.
import palladion.shader;

static const float kSlope = 1.15;      // how steep the sides of a cut are
static const float2 kSlab = float2(6.0, 4.0);

float hash3(int3 q) {
    uint h = uint(q.x) * 73856093u ^ uint(q.y) * 19349663u ^ uint(q.z) * 83492791u;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; h *= 0x27d4eb2du; h ^= h >> 13;
    return float(h & 0xffffffu) / 16777215.0;
}
float noise3(float3 x) {
    const int3 i = int3(floor(x));
    const float3 f = frac(x), u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    const float a = lerp(lerp(hash3(i), hash3(i + int3(1, 0, 0)), u.x), lerp(hash3(i + int3(0, 1, 0)), hash3(i + int3(1, 1, 0)), u.x), u.y);
    const float b = lerp(lerp(hash3(i + int3(0, 0, 1)), hash3(i + int3(1, 0, 1)), u.x), lerp(hash3(i + int3(0, 1, 1)), hash3(i + 1), u.x), u.y);
    return lerp(a, b, u.z);
}
// Small round holes, `share` of the cells have one: how deep it is here, 0 to 1.
float holes(float2 x, float share, int kind) {
    const int2 i = int2(floor(x));
    float deep = 0.0;
    for (int k = 0; k < 9; ++k) {
        const int2 c = i + int2(k % 3 - 1, k / 3 - 1);
        const float chance = hash3(int3(c, kind));
        if (chance > share) continue;
        const float2 to = x - float2(c) - float2(hash3(int3(c, kind + 1)), hash3(int3(c, kind + 2)));
        const float r = 0.12 + 0.38 * chance / share;
        deep = max(deep, r * 2.0 * smoothstep(1.0, 0.25, length(to * float2(1.0, 1.0 + hash3(int3(c, kind + 3)))) / r));
    }
    return deep;
}
// Sums of finer and finer noise, leaving out what is finer than a pixel (`fine`: a pixel's side here). About 0.
float fbm(float3 x, float fine, int octaves) {
    float sum = 0.0, gain = 0.5, size = 1.0;
    for (int k = 0; k < 7 && k < octaves; ++k) {
        if (size < fine) break;
        sum += gain * (noise3(x + 17.3 * float(k)) - 0.5) * resolved(size, fine);
        x = 2.03 * float3(0.80 * x.y + 0.60 * x.z, -0.80 * x.x + 0.36 * x.y - 0.48 * x.z, -0.60 * x.x - 0.48 * x.y + 0.64 * x.z);
        size *= 0.5; gain *= 0.5;
    }
    return sum;
}

// ------------------------------------------------------------------ the sky, and the air between
float3 airColour(float3 way, float3 sunset, float3 low, float3 glow, float3 high) {
    const float up = max(way.z, 0.0);
    const float near = max(dot(normalize(way.xy), sunset.xy), 0.0);
    const float band = exp(-up * 14.0);
    return lerp(high, low, exp(-up * 6.0)) + glow * band * (0.05 + 0.95 * near * near * near * near * near * near);
}

float3 hazeOf(float3 way, float3 sunset, float3 low, float3 glow, float3 high, float air) { return airColour(float3(way.xy, 0.0), sunset, low, glow * lerp(0.30, 1.0, air * air * air), high); }

struct Sky : ISurfaceMaterial {
    struct Params { float3 eye; float3 sunset; float3 low; float3 glow; float3 high; float stars; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 way = normalize(at.position - p.eye);
        float3 light = airColour(way, p.sunset, p.low, p.glow, p.high);
        const float2 q = float2(atan2(way.x, way.y), way.z) * 95.0;
        const int2 cell = int2(floor(q));
        const float2 at0 = float2(hash3(int3(cell, 3)), hash3(int3(cell, 4))) * 0.7 + 0.15;
        const float chance = saturate(hash3(int3(cell, 5))), c2 = chance * chance, c4 = c2 * c2;
        const float bright = c4 * c4 * c4 * c2;
        const float px = max(length(ddxy(at, p.eye)) * 95.0, 0.03);
        light += p.stars * bright * exp(-dot(frac(q) - at0, frac(q) - at0) / (px * px)) * smoothstep(0.02, 0.25, way.z);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(light);
    }
    static float2 ddxy(MaterialPoint at, float3 eye) { return float2(length(at.positionX), 0.0) / length(at.position - eye); }
};

// ------------------------------------------------------------------ how far each place is from the strokes
struct Strokes : IDataTexel {
    // Of each point: its place, half its width, and when light comes to it, 4 more where the stroke goes on to the next
    // point, below 0 for a dot.
    struct Params { float4 pts[62]; float limit; float run; };  // `run`: how far light has come
    typealias Texel = float4;  // from the edge of a cut, below 0 inside; how far along it; when light comes to it; from what is lit
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float2 at = ((float2(xy) + 0.5) / float2(extent) - 0.5) * kSlab;
        float3 best = float3(9.0, 0.0, 0.0);
        float gone = 0.0, bright = 9.0;
        for (int i = 0; i < 62; ++i) {
            const float4 a = p.pts[i];
            if (a.w < -0.5) {
                const float d = length(at - a.xy) - a.z;
                if (d < best.x) best = float3(d, 0.0, 9.0);
            }
            if (a.w < 3.5) { gone += 1.7; continue; }
            const float4 b = p.pts[min(i + 1, 61)];
            const float2 v = b.xy - a.xy;
            const float len2 = max(dot(v, v), 1e-8), h = saturate(dot(at - a.xy, v) / len2);
            const float d = length(at - a.xy - h * v) - lerp(a.z, b.z, h);
            const float from = a.w - 4.0, to = b.w > 3.5 ? b.w - 4.0 : b.w;
            if (d < best.x) best = float3(d, gone + h * sqrt(len2), lerp(from, to, h));
            if (min(from, to) < p.run) {
                const float part = saturate((p.run - from) / (abs(to - from) < 1e-4 ? 1e-4 : to - from));
                const float g = from <= to ? min(h, part) : max(h, part);
                bright = min(bright, length(at - a.xy - g * v) - lerp(a.z, b.z, g));
            }
            gone += sqrt(len2);
        }
        best.x = max(best.x, abs(at.y) - p.limit);
        return float4(best, max(bright, abs(at.y) - p.limit));
    }
};

// The picture of the signs comes as bytes; here it becomes one distance a texel.
struct Distances : IDataTexel {
    struct Params { Tex2D bytes; float span; };
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float4 c = p.bytes.Load(int3(int2(xy), 0));
        const float2 b = round(saturate(c.rg) * 255.0);
        return ((b.x * 256.0 + b.y) / 65535.0 - 0.5) * 2.0 * p.span;
    }
};

// ------------------------------------------------------------------ the slab
struct Slab : ISurfaceMaterial {
    struct Params {
        Tex2D field; Tex2D first; Tex2D second;
        Sampler smooth;
        float3 eye; float3 sun;
        float2 ghosts;      // how much is left of the two signs that were there
        float age;          // 0: rough sandstone, 1: dressed marble
        float swell;        // how bright it is
        float gold;         // how far the light has run through the cut, 0 to 1 and beyond
        float shade;        // what a place that the sun doesn't reach still has
        float wind; float gust;
        float4 tips; float dust;    // where the horns are being cut, and the dust that hangs there
        //     // how far the blown sand has come, and how thick it is
        float3 sunset, low, glow, high; float haze;
    };
    static const uint reads = 0;

    static float4 cutAt(Params p, float2 xy) {  // the cut's distance, the way along it, when light comes, the two old ones' depth
        const float2 uv = xy / kSlab + 0.5;
        const float3 c = p.field.SampleLevel(p.smooth, uv, 0.0).xyz;
        const float a = p.first.SampleLevel(p.smooth, uv, 0.0).x, b = p.second.SampleLevel(p.smooth, uv, 0.0).x;
        const float worn = p.ghosts.x * smoothstep(0.02, -0.06, a) + p.ghosts.y * smoothstep(0.02, -0.06, b);
        return float4(c, worn);
    }
    static float edgeAt(Params p, float d, float2 xy, float fine) {  // a hand's cut wavers, and the stone breaks out beside it
        const float rough = lerp(1.0, 0.10, p.age);
        const float waver = 0.030 * (noise3(float3(xy * 3.1, 4.0)) - 0.5) + 0.020 * (noise3(float3(xy * 9.0, 5.0)) - 0.5);
        const float broken = 0.030 * smoothstep(0.60, 0.9, noise3(float3(xy * 14.0, 6.0))) + 0.010 * (noise3(float3(xy * 37.0, 7.0)) - 0.5) * resolved(1.0 / 37.0, fine);
        return d + rough * (waver - broken);
    }
    static float height(Params p, float2 xy, float fine, bool all) {
        const float4 c = cutAt(p, xy);
        const float rough = lerp(1.0, 0.16, p.age);
        const float d = edgeAt(p, c.x, xy, fine);
        const float inside = smoothstep(0.0, -0.02, d);
        float h = -kSlope * max(-d, 0.0);
        h -= 0.012 * c.w * (1.0 - inside);
        h += rough * 0.036 * (noise3(float3(xy * 1.6, 1.0)) - 0.5) + rough * 0.013 * (noise3(float3(xy * 4.7, 2.0)) - 0.5);
        if (all) {
            // The marks a chisel leaves across the sides of the cut.
            const float along = c.y * 19.0 + 1.5 * noise3(float3(xy * 7.0, 9.0));
            const float tooth = abs(frac(along) - 0.5) * 2.0;
            h += lerp(1.0, 0.12, p.age) * inside * (0.0042 * tooth * tooth + 0.009 * (noise3(float3(xy * 40.0, 3.0)) - 0.5));
            h += rough * 0.016 * fbm(float3(xy * 11.0, 3.0), fine * 11.0, 5);
            h -= rough * 0.011 * holes(xy * 6.0 + 0.3 * float2(noise3(float3(xy * 24.0, 2.0)), noise3(float3(xy * 24.0, 3.0))), 0.16, 20);
            h -= rough * 0.0042 * holes(xy * 25.0 + 0.5 * noise3(float3(xy * 60.0, 5.0)), 0.55 * smoothstep(0.35, 0.8, noise3(float3(xy * 1.9, 46.0))) + 0.04, 40) * resolved(1.0 / 27.0, fine);
            // Two cracks that wander across.
            const float jag = 0.16 * (noise3(float3(xy.x * 2.3, 0.3, 31.0)) - 0.5) + 0.085 * (noise3(float3(xy.x * 7.0, xy.y * 2.0, 32.0)) - 0.5) + 0.04 * (noise3(float3(xy * 21.0, 33.0)) - 0.5);
            const float open = 0.0022 + 0.0060 * noise3(float3(xy.x * 5.0, 0.0, 34.0));
            const float one = abs(xy.y - 0.98 + 0.10 * xy.x + 1.3 * jag) / 1.05, two = abs(xy.y + 0.93 + 0.34 * xy.x - 1.6 * jag) / 1.15;
            const float cracks = smoothstep(1.0, 0.2, one / open) * smoothstep(-0.2, 0.5, xy.x) + smoothstep(1.0, 0.2, two / open) * smoothstep(0.1, -0.9, xy.x);
            h -= lerp(0.016, 0.003, p.age) * cracks;
        }
        return h;
    }

    static Material eval(Params p, MaterialPoint at) {
        const float fine = max(length(at.positionX), length(at.positionY));
        const float3 seen = normalize(at.position - p.eye);
        const float far = length(at.position - p.eye);
        const bool top = at.normal.z > 0.9;
        float3 q = at.position;
        float d = 9.0, lit = 1.0, worn = 0.0, when = 9.0;
        float3 n = at.normal;
        if (top) {
            const float base = at.position.z;
            // Down the line of sight to where it meets the stone.
            float3 v = seen / max(-seen.z, 0.15);
            float gone = 0.0;
            const bool distant = fine > 0.005;
            for (int k = 0; k < 20; ++k) {
                if (distant && k > 5) break;
                const float2 xy = q.xy + v.xy * gone;
                const float over = -gone - min(height(p, xy, fine, false), 0.0);
                if (over < 0.0004) break;
                gone += over / (1.0 + 1.3 * length(v.xy));
            }
            q = float3(q.xy + v.xy * gone, base - gone);
            const float e = max(fine * 0.8, 0.0024);
            const float hx = height(p, q.xy + float2(e, 0), fine, true) - height(p, q.xy - float2(e, 0), fine, true);
            const float hy = height(p, q.xy + float2(0, e), fine, true) - height(p, q.xy - float2(0, e), fine, true);
            n = normalize(float3(-hx, -hy, 2.0 * e));
            // Up towards the sun, out of the cut.
            const float2 aside = p.sun.xy / max(p.sun.z, 0.03);
            const float start = height(p, q.xy, fine, false);
            float room = 1.0;
            for (int k = 1; k <= 24; ++k) {
                if (distant && k % 4 != 0) continue;
                const float s = float(k * k) / 576.0 * 0.17;
                const float over = start + s + 0.0015 - height(p, q.xy + aside * s, fine, false);
                room = min(room, 0.5 + over / (0.09 * s + 0.0025));
            }
            lit = saturate(room);
            const float4 c = cutAt(p, q.xy);
            d = edgeAt(p, c.x, q.xy, fine); worn = c.w; when = c.z;
        } else {
            const float bump = 0.35 * lerp(1.0, 0.4, p.age);
            const float3 g = float3(noise3(q * 9.0) - 0.5, noise3(q * 9.0 + 7.0) - 0.5, noise3(q * 9.0 + 13.0) - 0.5);
            n = normalize(n + bump * g);
        }
        const float inside = smoothstep(0.004, -0.012, d);

        n = normalize(n - (1.0 - lit) * max(dot(n, p.sun), 0.0) * p.sun + float3(0.0, 0.0, 1e-4));

        // Sandstone, its beds, stains and grains, and marble with its veins.
        const float cloud = noise3(float3(q.xy * 0.9, 41.0)) * 0.6 + noise3(float3(q.xy * 2.3, 42.0)) * 0.4;
        const float lay = q.y * 0.9 + 0.32 * q.x + 0.35 * noise3(float3(q.xy * 0.8, 43.0));
        const float beds = noise3(float3(lay * 7.0, 0.5, 1.0)) * 0.6 + noise3(float3(lay * 23.0, q.x * 0.3, 2.0)) * 0.4;
        const float3 qr = float3(0.80 * q.x + 0.60 * q.y, 0.80 * q.y - 0.60 * q.x, q.z);
        const float grain = (noise3(qr * 95.0) - 0.5) * resolved(1.0 / 95.0, fine) + 0.8 * (noise3(qr.yxz * 48.0 + 5.0) - 0.5);
        const float iron = smoothstep(0.62, 0.82, noise3(float3(q.xy * 5.2, 44.0)) * 0.7 + 0.3 * noise3(float3(q.xy * 21.0, 45.0)));
        float3 sand = lerp(float3(0.50, 0.255, 0.115), float3(0.70, 0.44, 0.235), saturate(0.15 + 0.55 * cloud + 0.45 * beds));
        sand = lerp(sand, float3(0.30, 0.135, 0.065), 0.45 * iron) * (1.0 + 0.42 * grain);
        const float bend = fbm(q * 0.9 + 3.0, fine * 0.9, 5);
        const float thin = saturate(1.0 - abs(sin(2.1 * q.x + 1.3 * q.y + 7.0 * bend)) * 2.6), line = thin * thin;
        float3 marble = lerp(float3(0.665, 0.545, 0.415), float3(0.38, 0.29, 0.215), 0.40 * line);
        marble *= 0.93 + 0.14 * cloud + 0.10 * grain;
        float3 colour = lerp(sand, marble, p.age);
        colour *= lerp(1.0, lerp(1.22, 1.06, p.age), inside);              // fresh stone in the cut
        colour *= 1.0 - 0.20 * saturate(worn) * (1.0 - inside);
        colour *= lerp(p.shade, 1.0, lit);

        // Sand that the wind drives over it.
        float over = 0.0;
        if (top && p.gust > 0.001) {
            const float2 w = float2(q.x * 0.985 + q.y * 0.17, q.y * 0.985 - q.x * 0.17);
            const float broad = noise3(float3((w.x - p.wind) * 0.55, w.y * 1.5, 51.0));
            const float ropes = noise3(float3((w.x - p.wind * 1.10) * 1.3, w.y * 7.0 + 1.2 * noise3(float3((w.x - p.wind) * 1.1, w.y * 2.0, 54.0)), 52.0));
            const float grains = noise3(float3((w.x - p.wind * 1.25) * 7.0, w.y * 70.0, 53.0));
            over = saturate(p.gust * smoothstep(0.32, 0.85, broad * 0.45 + ropes * 0.40 + grains * 0.22));
            colour = lerp(colour, float3(0.70, 0.45, 0.25), over);
            n = normalize(lerp(n, float3(0.0, 0.0, 1.0), 0.8 * over));
        }

        if (top && p.dust > 0.001) {
            const float2 l = q.xy - p.tips.xy, r = q.xy - p.tips.zw;
            const float swirl = noise3(float3(q.xy * 4.0 - float2(p.wind * 0.12, 0.0), p.wind * 0.35)) * 0.6 + noise3(float3(q.xy * 11.0 - float2(p.wind * 0.3, 0.0), p.wind * 0.8 + 9.0)) * 0.4;
            const float puff = saturate(p.dust * (exp(-dot(l, l) / 0.05) + exp(-dot(r, r) / 0.05)) * smoothstep(0.25, 0.75, swirl));
            colour = lerp(colour, float3(0.74, 0.52, 0.32), puff);
            n = normalize(lerp(n, float3(0.0, 0.0, 1.0), puff));
        }

        // The light that runs through the cut, and what it throws on the stone beside it.
        const float3 fire = float3(1.0, 0.43, 0.085);
        const float core = smoothstep(-0.012, -0.120, d);
        const float on = smoothstep(0.0, 0.10, p.gold - when);
        const float ahead = (p.gold - when - 0.05) / 0.07;
        const float front = exp(-min(ahead * ahead, 40.0)) * (p.gold < 1.12 ? 1.0 : 0.0);
        float3 light = inside * (on * p.swell * (float3(1.0, 0.40, 0.07) * 1.7 + float3(1.0, 0.60, 0.20) * 3.6 * core) + float3(1.0, 0.46, 0.10) * 4.0 * front + float3(1.0, 0.16, 0.01) * 0.9 * smoothstep(-0.16, 0.05, p.gold - when) * (1.0 - on) * (p.gold > -0.15 ? 1.0 : 0.0));
        const float beside = top ? max(p.field.SampleLevel(p.smooth, q.xy / kSlab + 0.5, 0.0).w, 0.0) : 9.0;
        light += p.swell * fire * colour * (1.0 - inside) * (2.2 * exp(-beside / 0.035) + 1.2 * exp(-beside / 0.16) + 0.25 * exp(-beside / 0.5));

        const float air = 1.0 - exp(-far * p.haze);
        const float rough = lerp(0.95, 0.55, p.age);
        return metalRough(colour * (1.0 - air), 0.0, rough).withNormal(n)
            .emitting(light * (1.0 - air) + air * hazeOf(seen, p.sunset, p.low, p.glow, p.high, air))
            .occluded(saturate(1.0 + 5.0 * min(d, 0.0)));
    }
};

// ------------------------------------------------------------------ the city
struct Block : ISurfaceMaterial {
    struct Params {
        Tex2D signs; Sampler smooth;
        float3 eye;
        float wave;         // how far from the slab the signs burn
        float gold;
        float3 sunset, low, glow, high; float haze;
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float fine = max(length(at.positionX), length(at.positionY));
        const float3 seen = normalize(at.position - p.eye);
        const float far = length(at.position - p.eye);
        const float3 q = at.position;
        float3 n = at.normal;
        const bool top = at.uv.x >= 0.0 && at.uv.x <= 1.0, upright = n.z < 0.5;
        float d = 9.0, px = 1.0;
        const float2 cell = floor(at.uv * 8.0);
        const float kind = hash3(int3(int2(floor(q.xy / 7.0)), 2));

        float2 slope = 0.0;
        if (top) {
            px = max(length(at.uvX), length(at.uvY)) * 8.0 * 2.32;      // a pixel's side, in a sign's units
            d = p.signs.SampleLevel(p.smooth, at.uv, 0.0).x;
            const float e = 1.0 / 1280.0;
            const float2 g = float2(p.signs.SampleLevel(p.smooth, at.uv + float2(e, 0), 0.0).x - p.signs.SampleLevel(p.smooth, at.uv - float2(e, 0), 0.0).x,
                                    p.signs.SampleLevel(p.smooth, at.uv - float2(0, e), 0.0).x - p.signs.SampleLevel(p.smooth, at.uv + float2(0, e), 0.0).x);
            slope = -g / max(length(g), 1e-5) * saturate(0.5 - d / max(px, 0.02)) * 1.0;
        }
        const float h0 = fbm(q * 3.0, fine * 3.0, 4);
        const float e2 = max(fine, 0.004);
        const float3 bump = float3(fbm((q + float3(e2, 0, 0)) * 3.0, fine * 3.0, 4) - h0, fbm((q + float3(0, e2, 0)) * 3.0, fine * 3.0, 4) - h0,
                                   fbm((q + float3(0, 0, e2)) * 3.0, fine * 3.0, 4) - h0) / e2;
        n = normalize(n - 0.075 * bump + (upright ? float3(slope.x, 0.0, slope.y) : float3(slope, 0.0)));

        const float window = top ? smoothstep(0.5, 0.36, abs(frac(at.uv.x * 8.0) - 0.5)) * smoothstep(0.5, 0.36, abs(frac(at.uv.y * 8.0) - 0.5)) : 0.0;
        const float3 tone = lerp(float3(0.40, 0.33, 0.27), float3(0.58, 0.50, 0.42), noise3(float3(q.xy * 0.31, 1.0)));
        float3 colour = tone * (1.0 + 1.1 * h0 + 0.8 * fbm(q * 13.0, fine * 13.0, 3));
        colour *= lerp(1.0, 0.35, smoothstep(-0.5, -1.4, q.z));

        const float cover = saturate(0.5 - d / max(px, 0.012));
        const float from = length(q.xy * float2(1.0, 1.15));
        const float late = from + 5.0 * max(q.z - 0.6, 0.0) + 2.6 * (noise3(float3(q.xy * 0.42, 61.0)) - 0.5);
        const float on = p.gold * smoothstep(0.0, 1.2 + 0.10 * from, p.wave - late);
        const float past = (p.wave - late - 0.8) / 1.2;
        const float front = exp(-min(past * past, 40.0));
        const float3 fire = lerp(float3(1.0, 0.36, 0.055), float3(1.0, 0.47, 0.115), hash3(int3(int2(cell), 9)));
        const float core = smoothstep(-0.005, -0.075, d - 0.35 * px);
        float3 light = on * cover * (fire * 0.80 + float3(1.0, 0.48, 0.11) * 1.25 * core) * (1.0 + 2.4 * front);
        light += on * fire * colour * window * (1.0 - cover) * (1.6 * exp(-max(d, 0.0) / 0.05) + 0.8 * exp(-max(d, 0.0) / 0.17));

        light += on * fire * colour * saturate(1.0 - at.normal.z) * 0.22 * exp(-max(q.z + 1.6, 0.0) / 0.55);           // from the streets

        const float air = 1.0 - exp(-far * p.haze);
        return metalRough(colour * (1.0 - air), 0.0, 0.85).withNormal(n)
            .emitting(light * (1.0 - 0.6 * air) + air * hazeOf(seen, p.sunset, p.low, p.glow, p.high, air))
            .occluded(saturate(1.0 - 0.6 * cover));
    }
};

// Sparks that rise from the signs.
struct Spark : ISurfaceMaterial {
    struct Params { [Color] float3 colour; float bright; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        return metalRough(float3(0.0), 0.0, 1.0).emitting(p.colour * p.bright * smoothstep(5.0, 0.5, at.position.z));
    }
};

// ------------------------------------------------------------------ what the lens does
struct Glow : IFramePasses, IPassSize {
    struct Params { [Range(0.0, 4.0)] float radius; float amount; float over; Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 c = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) c.rgb = max(c.rgb - p.over, 0.0);
            mean += 0.25 * c;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean.rgb, own.a);
    }
};

// A lens close to the stone: sharp along the middle, soft towards the edges, as `amount` says in the frame's units.
struct Lens : IFrameFilter {
    struct Params { float amount; };
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const float2 q = at.position - float2(0.0, -0.1);
        const float off = smoothstep(3.6, 6.6, abs(q.y) * 1.35) + 0.8 * smoothstep(4.0, 9.0, abs(q.x));
        const float r = p.amount * saturate(off) / at.step;
        if (r < 0.6) return frame.load(int2(0));
        float4 sum = 0.0;
        for (int k = 0; k < 40; ++k) {
            const float a = 2.39996 * float(k), d = r * sqrt((float(k) + 0.5) / 40.0);
            sum += frame.load(int2(round(d * float2(cos(a), sin(a)))));
        }
        return sum / 40.0;
    }
};

struct Film : IFrameEffect {
    struct Params { float dark; float grain; float frame; float rich; float deep; };  // colour and contrast
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float edge = smoothstep(4.0, 9.5, length(at.position * float2(1.0, 1.25)));
        const float g = random(seed, 0, int3(int2(floor(at.position / 0.011)), int(p.frame))) - 0.5;
        float3 c = encoded(max(colour.rgb * (1.0 - p.dark * edge), 0.0));
        c = lerp(dot(c, float3(0.3, 0.55, 0.15)), c, p.rich);
        c = saturate(c);
        c = lerp(c, c * c * (3.0 - 2.0 * c), p.deep) + p.grain * g * (1.0 - 0.6 * c);
        return float4(linear(saturate(c)), colour.a);
    }
};
