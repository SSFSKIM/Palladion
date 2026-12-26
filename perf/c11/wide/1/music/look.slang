// The light of the piano: what its strings give off after a hammer, and what that light does to wood, felt, lacquer and brass.
import palladion.shader;

static const int HITS = 112;
static const int NOTES = 28;

static const float3 COOL = float3(0.50, 0.74, 1.00);  // the trill
static const float3 WARM = float3(1.00, 0.53, 0.17);  // the chord it comes home to

// ---------------------------------------------------------------- what was struck, and when
// A row a note, a column a moment: how much light a string gives off at the hammer. x: cool, y: warm.
struct Struck : IDataTexel {
    struct Params { float4 hits[HITS]; float4 tone[NOTES]; float seconds; };
    typealias Texel = float2;
    static float2 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float t = (float(xy.x) + 0.5) / float(extent.x) * p.seconds;
        float2 sum = 0.0;
        for (int i = 0; i < HITS; ++i) {
            const float4 h = p.hits[i];
            const float since = t - h.y;
            if (int(h.x) != int(xy.y) || h.z <= 0.0 || since <= 0.0) continue;
            const float brief = 0.065 * p.tone[int(xy.y)].x;  // a long string's blow is a longer one
            const float ring = (1.0 - exp(-since / 0.005)) * (exp(-since / brief) + lerp(0.008 * exp(-since / 0.4), 0.13 * exp(-since / 1.3), h.w));  // the chord goes on glowing
            sum += h.z * ring * float2(1.0 - h.w, h.w);
        }
        return sum;
    }
};

float2 history(Tex2D struck, Sampler smooth, int row, float t, float seconds) {
    if (t <= 0.0) return 0.0;
    return struck.SampleLevel(smooth, float2(t / seconds, (float(row) + 0.5) / float(NOTES)), 0.0).xy;
}

// The light at the share s of a string's length: the blow runs both ways from the hammer and comes back from the ends.
float3 ringing(Tex2D struck, Sampler smooth, int row, float s, float beta, float way, float now, float seconds) {
    float2 sum = 0.0;
    float left = 1.0;
    for (int k = 0; k < 3; ++k) {
        const float lap = 2.0 * float(k);
        if (s - beta + lap >= 0.0) sum += left * history(struck, smooth, row, now - (s - beta + lap) * way, seconds);
        if (beta - s + lap >= 0.0) sum += left * history(struck, smooth, row, now - (beta - s + lap) * way, seconds);
        left *= 0.30;
        sum += left * history(struck, smooth, row, now - (s + beta + lap) * way, seconds);
        sum += left * history(struck, smooth, row, now - (2.0 - s - beta + lap) * way, seconds);
        left *= 0.30;
    }
    const float most = max(sum.x, sum.y);
    return 2.0 * most / (0.12 + most) * (sum.x * COOL + 2.3 * sum.y * WARM);  // what is faint is fainter still, so that the blows stand out
}

// ---------------------------------------------------------------- the strings' light over their plane, seen from above
static const float2 PLAN = float2(-80.0, -45.0);  // the map's corner, in cm
static const float2 SPAN = float2(160.0, 280.0);

struct Field : IDataTexel {
    struct Params {
        float4 line[NOTES];   // x where the hammer strikes, slope, front end, bridge
        float4 tone[NOTES];   // seconds one way, where along it is struck, height, strength
        Tex2D struck; Sampler smooth;
        float now, seconds;
    };
    typealias Texel = float4;
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float2 at = PLAN + SPAN * (float2(xy) + 0.5) / float2(extent);
        float3 sum = 0.0;
        for (int i = 0; i < NOTES; ++i) {
            const float4 l = p.line[i], n = p.tone[i];
            if (n.w <= 0.0 || at.y < l.z || at.y > l.w) continue;
            const float d = (at.x - l.x - l.y * at.y) / 0.42;
            if (abs(d) > 2.6) continue;
            sum += exp(-d * d) * ringing(p.struck, p.smooth, i, (at.y - l.z) / (l.w - l.z), n.y, n.x, p.now, p.seconds);
        }
        return float4(sum, 1.0);
    }
};

// The same, spread as light is some centimetres away.
struct Spill : IDataPasses {
    struct Params { Tex2D field; Sampler smooth; float wide; int stride; };
    typealias Texel = float4;
    static int passes(Params p, int2 extent) { return 3; }
    static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {
        if (pass.first) {
            float4 mean = 0.0;
            for (int k = 0; k < 9; ++k)
                mean += p.field.SampleLevel(p.smooth, (float2(xy) + (float2(k % 3, k / 3) + 0.5) / 3.0) / float2(extent), 0.0) / 9.0;
            return mean;
        }
        const int2 way = pass.last ? int2(0, 1) : int2(1, 0);
        float4 sum = 0.0;
        float whole = 0.0;
        for (int k = -9; k <= 9; ++k) {
            const float w = exp(-0.5 * float(k * k * p.stride * p.stride) / (p.wide * p.wide));
            sum += w * before.load(clamp(int2(xy) + p.stride * k * way, int2(0), int2(extent) - 1));
            whole += w;
        }
        return sum / whole;
    }
};

float3 lookup(Tex2D map, Sampler smooth, float2 at) {
    const float2 uv = (at - PLAN) / SPAN;
    if (any(uv < 0.0) || any(uv > 1.0)) return 0.0;
    return map.SampleLevel(smooth, uv, 0.0).rgb;
}

// What of the strings' light falls on a point that faces n.
float3 falls(Tex2D field, Tex2D spill, Tex2D wide, Sampler smooth, float3 at, float3 n) {
    const float off = abs(at.z);
    const float3 soft = lookup(spill, smooth, at.xy) / (1.0 + off * off / 40.0);
    const float3 close = lookup(field, smooth, at.xy) * 0.30 * exp(-off * off / 0.8);
    const float towards = at.z > 0.0 ? -n.z : n.z;
    return (soft * 1.7 + close) * (0.55 + 0.45 * towards) + 0.9 * lookup(wide, smooth, at.xy) * (0.7 + 0.3 * towards);
}

// ---------------------------------------------------------------- noise
struct Grit : IDataTexel {
    struct Params { int unused; };
    typealias Texel = float4;
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const int3 at = int3(int2(xy), 0);
        return float4(random(seed, 0u, at), random(seed, 1u, at), random(seed, 2u, at), random(seed, 3u, at));
    }
};

// Smooth random numbers, four at a time, about one hill a unit.
float4 cells(Tex2D grit, Sampler tiled, float3 at) {
    const float layer = floor(at.z), t = smoothstep(0.0, 1.0, at.z - layer);
    const float2 q = at.xy;
    const float2 cell = floor(q), f = smoothstep(0.0, 1.0, q - cell);
    const float2 on = cell + 0.5 + f;
    return lerp(grit.SampleLevel(tiled, (on + layer * float2(37.0, 17.0)) / 256.0, 0.0), grit.SampleLevel(tiled, (on + (layer + 1.0) * float2(37.0, 17.0)) / 256.0, 0.0), t);
}

// ---------------------------------------------------------------- what things are made of
// kind 0: plain. 1: felt. 2: wood, its grain along y. 3: the cast plate. 4: lacquer. 5: spruce under varnish. 6: the lid, a dark mirror.
struct Stuff : ISurfaceMaterial {
    struct Params {
        [Color] float3 tint;
        [Color] float3 vein;
        float metal, rough, shine;
        float warmth;        // how bright the warm lamp is
        int kind;
        float3 eye;
        Tex2D field, spill, wide, plan, grit; Sampler smooth, tiled;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 x = at.position;
        const float step = max(length(at.positionX), length(at.positionY));
        float3 colour = p.tint;
        float rough = p.rough;
        float3 n = at.normal;
        if (p.kind == 1) {
            const float4 fuzz = cells(p.grit, p.tiled, x * float3(24.0, 14.0, 24.0));
            colour *= lerp(1.0, 0.86 + 0.28 * fuzz.x, resolved(0.05, step)) * (0.95 + 0.10 * cells(p.grit, p.tiled, x * 2.5).x);
            n = normalize(n + 0.30 * resolved(0.05, step) * (fuzz.yzw - 0.5));
        } else if (p.kind == 2) {
            const float bar = floor(x.x / 0.7);
            const float ring = cells(p.grit, p.tiled, float3(x.x * 9.0, x.y * 0.5, x.z * 9.0 + bar * 7.0)).x;
            const float pore = cells(p.grit, p.tiled, float3(x.x * 40.0, x.y * 2.2, x.z * 40.0)).y;
            colour = lerp(p.tint, p.vein, saturate(0.75 * ring + 0.35 * (pore - 0.4) * resolved(0.03, step)));
        } else if (p.kind == 3) {
            const float4 cast = cells(p.grit, p.tiled, x * 9.0), broad = cells(p.grit, p.tiled, x * 1.7);
            n = normalize(n + 0.10 * resolved(0.11, step) * (cast.xyz - 0.5));
            rough += 0.10 * (broad.x - 0.5);
            colour *= 0.93 + 0.14 * broad.y;
        } else if (p.kind == 5) {
            const float2 g = float2(0.80 * x.x - 0.60 * x.y, 0.60 * x.x + 0.80 * x.y);  // across the grain, and along it
            const float4 slow = cells(p.grit, p.tiled, float3(g * float2(0.6, 0.04), 1.0));
            const float wave = g.x + 0.5 * cells(p.grit, p.tiled, float3(g * float2(0.08, 0.02), 0.0)).x;
            const float line = 0.5 + 0.5 * sin(6.2832 * wave / 0.23 + 2.0 * slow.x);
            const float late = lerp(0.35, line * line * line, resolved(0.23, step));
            const float plank = random(5u, 0u, int3(int(floor(wave / 11.0)), 0, 0));
            colour = lerp(p.tint, p.vein, 0.55 * late + 0.22 * slow.y) * (0.90 + 0.18 * plank);
        }
        const float3 fallen = falls(p.field, p.spill, p.wide, p.smooth, x, n);
        float3 light = colour * lerp(1.0, 0.45, p.metal) * fallen * p.shine;
        if (p.kind >= 4) {  // the polish: the strings' plane as it is seen in it
            const float3 v = normalize(x - p.eye);
            const float3 r = reflect(v, at.normal);
            const float down = -x.z / r.z;
            if (down > 0.0) {
                const float2 hit = x.xy + down * r.xy;
                const float edge = 1.0 - saturate(-dot(v, at.normal));
                const float mirror = 0.045 + 0.955 * pow(edge, 5.0);
                if (p.kind == 6) {
                    float3 seen = 0.0;
                    for (int k = 0; k < 14; ++k) {
                        const float a = 2.39996 * float(k);
                        const float2 off = 0.012 * down * sqrt((float(k) + 0.5) / 14.0) * float2(cos(a), sin(a));
                        seen += lookup(p.plan, p.smooth, hit + off) * (0.30 * p.warmth * float3(1.0, 0.70, 0.40) + 0.04 * COOL + lookup(p.spill, p.smooth, hit + off)) / 14.0;
                        seen += 6.0 * lookup(p.field, p.smooth, hit + off) / 14.0;
                    }
                    light += seen * (0.10 + 0.9 * mirror);
                } else {
                    light += (0.35 * lookup(p.field, p.smooth, hit) + lookup(p.spill, p.smooth, hit)) * mirror * 2.0;
                }
            }
        }
        return metalRough(colour, p.metal, saturate(rough)).withNormal(n).emitting(light);
    }
};

// A string: steel, or wound with copper, and the light that runs along it.
struct Wire : ISurfaceMaterial {
    struct Params {
        [Color] float3 tint;
        float4 line, tone;
        float3 eye;
        int row;
        float wound, gain, now, seconds, slope, thick;
        Tex2D struck; Sampler smooth;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float step = max(abs(at.positionX.y), abs(at.positionY.y));
        // Thinner than a pixel or two, a string has one side: the one that faces the eye. Its own roundness would sparkle.
        const float3 to = normalize(p.eye - at.position), way = normalize(float3(p.slope, 1.0, 0.0));
        const float thin = saturate(1.4 * min(length(at.positionX), length(at.positionY)) / p.thick);
        const float3 round = normalize(lerp(at.normal, normalize(to - way * dot(to, way)), 0.9 * thin));
        float3 n = round;
        float3 colour = p.tint;
        if (p.wound > 0.0) {
            const float turn = 6.2832 * at.position.y / p.wound;
            const float seen = resolved(0.4 * p.wound, step);
            n = normalize(n + float3(0.0, 0.55 * seen * cos(turn), 0.0));
            colour *= lerp(0.80, 0.62 + 0.38 * sin(turn), seen);
        }
        colour *= lerp(1.0, p.wound > 0.0 ? 0.30 : 0.42, thin);
        float3 light = 0.0;
        if (p.row >= 0) {
            const float s = saturate((at.position.y - p.line.z) / (p.line.w - p.line.z));
            const float facing = saturate(dot(round, to));
            light = p.gain * ringing(p.struck, p.smooth, p.row, s, p.tone.y, p.tone.x, p.now, p.seconds) * (0.25 + 0.75 * facing * facing);
            light /= 1.0 + 0.22 * thin * max(light.r, light.b);  // so that a thin bright line keeps soft edges
        }
        return metalRough(colour, 1.0, lerp(0.27, 0.38, thin)).withNormal(n).emitting(light);
    }
};

// ---------------------------------------------------------------- the lens
// The engine draws 3D all sharp. What a pixel shows lies on a few planes, so how far off it is follows from the camera alone.
struct Lens : IFramePasses {
    struct Params {
        float3 eye, right, up, back;
        float tangent;    // the tangent of half the view
        float focus;      // cm ahead
        float open;       // how large a far point becomes, in the frame's units
        float4 dampers;   // y from, y to, height, last x
        float4 lid;       // its hinge, x and z; how steeply it stands, sine and cosine
    };
    static int passes(Params p, int2 extent, float step) { return 3; }

    static float ahead(Params p, float2 seen) {
        const float3 ray = -p.back + (p.right * seen.x + p.up * seen.y) * (p.tangent / 4.0);
        float far = 400.0;
        if (ray.z < -1e-4) {
            far = min(far, -p.eye.z / ray.z);
        }
        // the row of dampers, a long box
        const float3 low = float3(-70.0, p.dampers.x, 0.0), high = float3(p.dampers.w, p.dampers.y, p.dampers.z);
        const float3 a = (low - p.eye) / ray, b = (high - p.eye) / ray;
        const float3 near = min(a, b), away = max(a, b);
        const float enters = max(near.x, max(near.y, near.z)), leaves = min(away.x, min(away.y, away.z));
        if (enters < leaves && enters > 0.0) far = min(far, enters);
        // the lid
        const float falls = p.lid.w * ray.z - p.lid.z * ray.x;
        const float t = (p.lid.z * (p.eye.x - p.lid.x) - p.lid.w * (p.eye.z - p.lid.y)) / (abs(falls) > 1e-5 ? falls : 1e-5);
        const float3 hit = p.eye + t * ray;
        if (t > 0.0 && t < far && hit.x > p.lid.x && hit.x < 45.0 && hit.y < 225.0 && hit.y > -20.0) far = t;
        return far;
    }
    // Its circle's radius, below 0 in front of what is sharp.
    static float circle(Params p, float2 seen) {
        const float d = ahead(p, seen);
        return clamp(p.open * (d - p.focus) / d * (d > 350.0 ? 2.0 : 1.0), -0.42, 0.42);  // the lights of the hall, farther off than that
    }
    static float4 gather(Picture before, FramePoint at, float reach, int count, float turn) {
        const float4 own = before.load(at.pixel);
        const float r = abs(own.a) * reach;
        if (r < 0.7 * at.step) return own;
        float3 sum = own.rgb;
        float whole = 1.0;
        for (int k = 0; k < 72; ++k) {
            if (k >= count) break;
            const float far = r * sqrt((float(k) + 0.5) / float(count));
            const float a = 2.39996 * float(k) + turn;
            const int2 off = int2(round(far * float2(cos(a), sin(a)) / at.step));
            const float4 c = before.load(at.pixel + off);
            const float its = abs(c.a) > abs(own.a) && c.a > own.a ? abs(own.a) : abs(c.a);  // what lies behind doesn't spill over what is in front
            const float w = saturate((its * reach - far) / at.step + 1.5) + 0.02;
            sum += w * c.rgb;
            whole += w;
        }
        return float4(sum / whole, own.a);
    }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        if (pass.first) {
            // A thin bright line has steps where it is slanted: its neighbours weigh in, the brighter the less.
            float3 c = 0.0;
            float whole = 0.0;
            for (int k = 0; k < 5; ++k) {
                const float3 n = frame.load(at.pixel + int2(k == 1 ? 1 : k == 2 ? -1 : 0, k == 3 ? 1 : k == 4 ? -1 : 0)).rgb;
                const float w = (k == 0 ? 0.50 : 0.125) / (1.0 + max(n.r, max(n.g, n.b)));
                c += w * n;
                whole += w;
            }
            c /= whole;
            const float bright = max(c.r, max(c.g, c.b));
            return float4(c * (1.0 + 3.0 * bright * bright), circle(p, at.position));  // so that points of light stay bright as they spread
        }
        if (!pass.last) return gather(before, at, 1.0, 72, 0.0);
        const float4 c = gather(before, at, 0.16, 16, 1.0);
        const float bright = max(c.r, max(c.g, c.b));
        float b = bright;
        for (int k = 0; k < 6; ++k) b = b - (b + 3.0 * b * b * b - bright) / (1.0 + 9.0 * b * b);
        return float4(c.rgb * (bright > 1e-5 ? b / bright : 1.0), 1.0);
    }
};

// Light that spills from what is bright, by halves down to a small picture and up again.
struct Bloom : IFramePasses, IPassSize {
    struct Params { float radius, amount, from; Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 c = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) c.rgb *= smoothstep(p.from, p.from + 0.5, max(c.r, max(c.g, c.b)));
            mean += 0.25 * c;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean.rgb * (1.0 - 0.6 * saturate(own.rgb)), own.a);
    }
};

// What floats in the lamp's light: where each speck is seen, how large the lens makes it and how bright it is.
static const int MOTES = 96;
struct Motes : IDataTexel {
    struct Params {
        float3 eye, right, up, back;
        float tangent, focus, open, now;
    };
    typealias Texel = float4;
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const int k = int(xy.x);
        const float3 r = float3(random(21u, 0u, int3(k, 0, 0)), random(21u, 1u, int3(k, 0, 0)), random(21u, 2u, int3(k, 0, 0)));
        const float3 q = float3(random(21u, 3u, int3(k, 0, 0)), random(21u, 4u, int3(k, 0, 0)), random(21u, 5u, int3(k, 0, 0)));
        const bool close = k < 60;
        float3 x = close ? float3(-6.0, -11.0, 0.8) + r * float3(34.0, 30.0, 13.0) : float3(-60.0, -30.0, 4.0) + r * float3(120.0, 150.0, 44.0);
        x += (close ? 1.0 : 3.0) * (float3(0.5, 0.25, 0.30) * (q - 0.35) * p.now + 0.35 * sin(float3(0.7, 0.9, 0.6) * p.now * (0.6 + q.yzx) + 6.28 * q));
        const float3 v = x - p.eye;
        const float d = -dot(v, p.back);
        if (d < 2.0) return float4(100.0, 100.0, 0.0, 0.0);
        const float r0 = (close ? 0.0065 : 0.0045) * (0.6 + 0.8 * q.x);
        const float wide = min(length(float2(r0, p.open * (d - p.focus) / d)), 0.34);
        const float turning = 0.55 + 0.45 * sin(p.now * (1.5 + 3.0 * q.y) + 6.28 * q.z);
        return float4(float2(dot(v, p.right), dot(v, p.up)) * 4.0 / (p.tangent * d), wide,
                      (close ? 1.0 : 0.55) * turning * min(0.55, 1.32 * pow(r0 / wide, 1.25)));
    }
};

struct Dust : IFrameEffect {
    struct Params { Tex2D motes; float amount; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        float sum = 0.0;
        for (int k = 0; k < MOTES; ++k) {
            const float4 m = p.motes.Load(int3(k, 0, 0));
            const float off = length(at.position - m.xy);
            if (off > m.z + 2.0 * at.step) continue;
            sum += m.w * saturate((m.z - off) / max(at.step, 0.12 * m.z) + 0.5) ;
        }
        return float4(colour.rgb + sum * (0.25 + 0.5 * p.amount) * lerp(float3(0.75, 0.85, 1.0), float3(1.0, 0.72, 0.42), saturate(p.amount)), colour.a);
    }
};

struct Finish : IFrameEffect {
    struct Params { float corner, grain, beat, lift; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 q = at.position / float2(7.11, 4.0);
        float3 c = p.lift * colour.rgb * (1.0 - p.corner * smoothstep(0.35, 1.9, dot(q, q)));
        const float g = random(seed, 0u, int3(int2(floor(at.position / 0.0075)), int(p.beat))) - 0.5;
        const float3 e = encoded(max(c, 0.0));
        return float4(linear(saturate(e + p.grain * g * (0.35 + 0.65 * (1.0 - e)))), colour.a);
    }
};
