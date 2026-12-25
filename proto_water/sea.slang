import palladion.shader;

static const float kG = 9.81, kT = 7.4e-5, kTau = 6.2831853;

float2 mulc(float2 a, float2 b) { return float2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
float2 turnc(float phase) { return float2(cos(phase), sin(phase)); }

// ---- One tile of waves -----------------------------------------------------------------------------------------------

// height = Re sum c(k) exp(i (k.x - w t)) over a lattice of n x n waves, and with it what else the waves say at a place of
// the water: how far it is moved, the slopes, how much it is squeezed. Two real numbers go into one complex transform.
struct Lattice {
    float length, time, depth;
    int n;
    float2 wave(int2 i) { return float2(i.x < n / 2 ? i.x : i.x - n, i.y < n / 2 ? i.y : i.y - n) * (kTau / length); }
    float2 at(Field2<float2> waves, int2 i, float2 k) {
        const float q = max(sqrt(dot(k, k)), 1e-6);
        const float w = sqrt((kG * q + kT * q * q * q) * tanh(min(q * depth, 50.0)));
        const float turns = w * time / kTau;
        return mulc(waves.sample(i), turnc(-kTau * (turns - floor(turns))));
    }
    // c(k) with its mirrored wave's, so that the transform is a real number: (value for +, value for i times it)
    void pair(Field2<float2> waves, int2 i, out float2 k, out float2 even, out float2 odd) {
        k = wave(i);
        const float2 a = at(waves, i, k);
        const int2 j = int2((n - i.x) % n, (n - i.y) % n);
        const float2 b = at(waves, j, wave(j));
        even = 0.5 * float2(a.x + b.x, a.y - b.y);   // for multipliers m(k) that are real and even in k
        odd = float2(-even.y, even.x);               // and for i m(k) with m odd
    }
};
// The four numbers of texture `what` 0: moved (x, y, up), squeezed xy; 1: slopes x, y, squeezed xx, yy.
float4 spectrum(Lattice l, Field2<float2> waves, int2 i, int what, float chop) {
    float2 k, even, odd;
    l.pair(waves, i, k, even, odd);
    const float q = max(sqrt(dot(k, k)), 1e-6);
    float2 a, b, c, d;
    if (what == 0) { a = odd * (chop * k.x / q); b = odd * (chop * k.y / q); c = even; d = -even * (chop * k.x * k.y / q); }
    else { a = odd * k.x; b = odd * k.y; c = -even * (chop * k.x * k.x / q); d = -even * (chop * k.y * k.y / q); }
    return float4(a + float2(-b.y, b.x), c + float2(-d.y, d.x));
}

int stages(int n) { return n == 512 ? 3 : n == 256 ? 3 : n == 128 ? 3 : 2; }
void stage(int n, int s, out int radix, out int done) {
    // 512 = 8 8 8, 256 = 4 8 8, 128 = 2 8 8, 64 = 8 8
    const int first = n == 256 ? 4 : n == 128 ? 2 : 8;
    radix = s == 0 ? first : 8;
    done = s == 0 ? 1 : s == 1 ? first : first * 8;
}

struct Waves : IDataPasses {
    struct Params {
        Field2<float2> waves;
        float length;
        float time;
        float depth;
        float chop;
        [Range(0, 1)] int what;
    };
    typealias Texel = float4;
    static int passes(Params p, int2 extent) { return 1 + 2 * stages(extent.x); }
    static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {
        const int n = int(extent.x);
        const int2 o = int2(xy);
        if (pass.first) {
            Lattice l;
            l.length = p.length; l.time = p.time; l.depth = p.depth; l.n = n;
            return spectrum(l, p.waves, o, p.what, p.chop);
        }
        const int half = stages(n), s = (pass.index - 1) % half;
        const bool across = pass.index - 1 < half;
        int radix, done;
        stage(n, s, radix, done);
        const int at = across ? o.x : o.y;
        const int within = at % (done * radix), j = at / (done * radix) * done + within % done;
        const float2 w = turnc(kTau * float(within) / float(done * radix));
        float2 turned = float2(1.0, 0.0);
        float4 sum = 0.0;
        for (int r = 0; r < 8; ++r) {
            if (r >= radix) break;
            const int from = j + r * (n / radix);
            const float4 v = before.load(across ? int2(from, o.y) : int2(o.x, from));
            sum += float4(mulc(v.xy, turned), mulc(v.zw, turned));
            turned = mulc(turned, w);
        }
        return sum;
    }
};

// A tile and its smaller copies side by side: level 0 at the left, the others in a column beside it.
struct Copies : IDataPasses {
    struct Params { Tex2D tile; };
    typealias Texel = float4;
    static int passes(Params p, int2 extent) { return 9; }
    static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {
        const int n = int(extent.y);
        const int2 q = int2(xy);
        if (pass.first) return q.x < n ? p.tile.Load(int3(q, 0)) : float4(0.0);
        const int size = n >> pass.index;
        const int2 corner = int2(n, n - 2 * size);
        const int2 t = q - corner;
        if (any(t < 0) || any(t >= size)) return before.load(q);
        const int2 up = pass.index == 1 ? int2(0) : int2(n, n - 4 * size);
        return 0.25 * (before.load(up + 2 * t) + before.load(up + 2 * t + int2(1, 0)) + before.load(up + 2 * t + int2(0, 1)) + before.load(up + 2 * t + 1));
    }
};

// The squeeze (xx, yy, xy) of a few tiles at `moments` moments before, `every` seconds apart, side by side: what foam is found from.
struct Before : IDataPasses {
    struct Params {
        Field2<float2> one;
        Field2<float2> two;
        Field2<float2> three;
        float4 lengths;
        float moment;  // the number of the newest, whole
        float every;
        float depth;
        float chop;
        [Range(64, 256)] int n;
    };
    typealias Texel = float4;
    static int passes(Params p, int2 extent) { return 1 + 2 * stages(p.n); }
    static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {
        const int n = max(p.n, 64);
        const int2 box = int2(xy) / n, o = int2(xy) - box * n;
        if (pass.first) {
            Lattice l;
            l.length = box.y == 0 ? p.lengths.x : box.y == 1 ? p.lengths.y : p.lengths.z;
            l.time = (p.moment - float(box.x)) * p.every; l.depth = p.depth; l.n = n;
            float2 k, even, odd;
            if (box.y == 0) l.pair(p.one, o, k, even, odd); else if (box.y == 1) l.pair(p.two, o, k, even, odd); else l.pair(p.three, o, k, even, odd);
            const float q = max(sqrt(dot(k, k)), 1e-6);
            const float2 a = -even * (p.chop * k.x * k.x / q), b = -even * (p.chop * k.y * k.y / q), c = -even * (p.chop * k.x * k.y / q);
            return float4(a + float2(-b.y, b.x), c + float2(-even.y, even.x));
        }
        const int half = stages(n), s = (pass.index - 1) % half;
        const bool across = pass.index - 1 < half;
        int radix, done;
        stage(n, s, radix, done);
        const int at = across ? o.x : o.y;
        const int within = at % (done * radix), j = at / (done * radix) * done + within % done;
        const float2 w = turnc(kTau * float(within) / float(done * radix));
        float2 turned = float2(1.0, 0.0);
        float4 sum = 0.0;
        for (int r = 0; r < 8; ++r) {
            if (r >= radix) break;
            const int from = j + r * (n / radix);
            const float4 v = before.load(box * n + (across ? int2(from, o.y) : int2(o.x, from)));
            sum += float4(mulc(v.xy, turned), mulc(v.zw, turned));
            turned = mulc(turned, w);
        }
        return sum;
    }
};

// Four tiles, moved above and slopes below, each with its copies beside it, as one texture.
struct Sheet : IDataTexel {
    struct Params { Tex2D m0; Tex2D s0; Tex2D m1; Tex2D s1; Tex2D m2; Tex2D s2; Tex2D m3; Tex2D s3; };
    typealias Texel = float4;
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const int2 box = int2(xy) / int2(768, 512);
        const int3 q = int3(int2(xy) - box * int2(768, 512), 0);
        if (box.y == 0) return box.x == 0 ? p.m0.Load(q) : box.x == 1 ? p.m1.Load(q) : box.x == 2 ? p.m2.Load(q) : p.m3.Load(q);
        return box.x == 0 ? p.s0.Load(q) : box.x == 1 ? p.s1.Load(q) : box.x == 2 ? p.s2.Load(q) : p.s3.Load(q);
    }
};

// The boxes of `Before` and their smaller copies: level l of all boxes in a row of its own below, each half as large.
struct BeforeCopies : IDataPasses {
    struct Params { Tex2D boxes; };
    typealias Texel = float4;
    static int top(int l) { return 1536 - (1536 >> l); }  // where a level's rows begin, times 1
    static int passes(Params p, int2 extent) { return 7; }
    static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {
        const int2 q = int2(xy);
        const int l = pass.index;
        if (pass.first) return q.y < 768 ? p.boxes.Load(int3(q, 0)) : float4(0.0);
        const int2 t = q - int2(0, top(l));
        if (t.y < 0 || t.y >= (768 >> l) || t.x >= (int(extent.x) >> l)) return before.load(q);
        const int2 up = int2(0, top(l - 1)) + 2 * t;
        return 0.25 * (before.load(up) + before.load(up + int2(1, 0)) + before.load(up + int2(0, 1)) + before.load(up + 1));
    }
};

// Foam's own drawing: threads round cells of several sizes, 0 to 1 so that a share s of all places lies below s.
struct Lace : IDataTexel {
    struct Params { int cells; };
    typealias Texel = float4;
    static float walls(float2 uv, int cells, uint seed, uint number) {
        const float2 at = uv * float(cells);
        const int2 q = int2(floor(at));
        float2 near = 9.0;
        float2 to = 0.0;
        for (int k = 0; k < 9; ++k) {
            const int2 c = q + int2(k % 3 - 1, k / 3 - 1);
            const int3 w = int3((c.x + cells) % cells, (c.y + cells) % cells, 0);
            const float2 d = float2(c) + 0.1 + 0.8 * float2(random(seed, number, w), random(seed, number + 1u, w)) - at;
            const float r = length(d);
            if (r < near.x) { near = float2(r, near.x); } else if (r < near.y) near.y = r;
        }
        return near.y - near.x;
    }
    static float cloud(float2 uv, int cells, uint seed, uint number) {
        const float2 at = uv * float(cells);
        const int2 q = int2(floor(at));
        const float2 f = at - floor(at), t = f * f * (3.0 - 2.0 * f);
        float4 v;
        for (int k = 0; k < 4; ++k) v[k] = random(seed, number, int3((q.x + (k & 1)) % cells, (q.y + (k >> 1)) % cells, 0));
        return lerp(lerp(v.x, v.y, t.x), lerp(v.z, v.w, t.x), t.y);
    }
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float2 uv = (float2(xy) + 0.5) / float2(extent);
        const int n = max(p.cells, 2);
        const float2 bent = uv + 0.35 / float(n) * (float2(cloud(uv, 2 * n, seed, 20u), cloud(uv, 2 * n, seed, 21u)) - 0.5)
                               + 0.12 / float(n) * (float2(cloud(uv, 7 * n, seed, 22u), cloud(uv, 7 * n, seed, 23u)) - 0.5);
        const float a = walls(bent, n, seed, 1u), b = walls(bent, n * 5 / 2, seed, 3u), c = walls(bent, n * 6, seed, 5u);
        const float fine = cloud(uv, 24 * n, seed, 30u) * 0.5 + cloud(uv, 48 * n, seed, 31u) * 0.5;
        return float4(a, b, c, fine);
    }
};

// ---- The picture -----------------------------------------------------------------------------------------------------

struct Look : IFrameEffect {
    struct Params {
        Tex2D tiles; Tex2D past; Tex2D lace;
        Sampler smooth;   // repeats
        float4 lengths;   // of the tiles; 0 for one that isn't there
        float4 turns;
        float under;      // mean square slope of what lies under the finest tile
        float4 left;      // and all of each tile
        float4 lost;      // of each tile: the variance of its squeeze, x and y of the long two, z and w of the others
        float3 eye, look; // where from, where to
        float opening;    // half the height of view, as a tangent
        float3 sun;       // towards it
        float3 sun_light;
        float3 zenith, horizon, water;
        float4 foam;      // where it begins, how soft, how long it stays (s), size of its cells (m)
        float2 clock;     // seconds since the newest moment, seconds between moments
        float top;        // no wave is higher
        float haze;       // metres to 1/e
        float show;
        float wind;       // which way it blows
        float streaks;    // how far it draws old foam out
    };

    static float2 turned(float2 p, float a) { return float2(cos(a) * p.x + sin(a) * p.y, -sin(a) * p.x + cos(a) * p.y); }
    static float2 back(float2 p, float a) { return turned(p, -a); }

    // Of a tile with its copies, at a level between two of them.
    static float4 one(Tex2D t, int2 box, float2 uv, int level) {
        const float size = float(512 >> level);
        const float2 f = frac(uv) * size;
        // four texels by hand, since a tile repeats and its copies lie in one picture
        const float2 g = f - 0.5, w = frac(g);
        const int2 a = int2(floor(g)), corner = box * int2(768, 512) + (level == 0 ? int2(0) : int2(512, 512 - (1024 >> level)));
        const int m = (512 >> level) - 1;
        const float4 p = t.Load(int3(corner + (a & m), 0)), q = t.Load(int3(corner + ((a + int2(1, 0)) & m), 0));
        const float4 r = t.Load(int3(corner + ((a + int2(0, 1)) & m), 0)), u = t.Load(int3(corner + ((a + 1) & m), 0));
        return lerp(lerp(p, q, w.x), lerp(r, u, w.x), w.y);
    }
    static float4 tile(Tex2D t, int2 s, float2 uv, float level) {
        const float l = clamp(level, 0.0, 7.0);
        const int a = int(floor(l));
        const float4 v = one(t, s, uv, a);
        return l - float(a) < 0.01 ? v : lerp(v, one(t, s, uv, min(a + 1, 7)), l - float(a));
    }
    // How far the water at rest place x is moved. `width`: metres that the asker covers.
    static float3 moved(Params p, float2 x, float width) {
        float3 d = 0.0;
        for (int i = 0; i < 4; ++i) {
            const float L = p.lengths[i];
            if (L <= 0.0 || width > L * 0.25) continue;
            const float2 uv = turned(x, p.turns[i]) / L + 0.5 / 512.0;
            const float level = log2(max(width * 512.0 / L, 1.0));
            const float4 v = tile(p.tiles, int2(i, 0), uv, level);
            d += float3(back(v.xy, p.turns[i]), v.z);
        }
        return d;
    }
    static float2 rest(Params p, float2 place, float width, int times) {
        float2 x = place;
        for (int k = 0; k < 10; ++k) { if (k >= times) break; x = place - moved(p, x, width).xy; }
        return x;
    }

    // What the slopes are there, in the scene: (d up/dx, d up/dy), squeeze xx, yy, xy; and the mean square of what is finer.
    static void slopes(Params p, float2 x, float2 along, float width, float narrow, inout float2 up, inout float3 squeeze, inout float fine) {
        for (int i = 0; i < 4; ++i) {
            const float L = p.lengths[i];
            if (L <= 0.0) continue;
            if (narrow > L * 0.25) { fine += p.left[i]; continue; }
            const float a = p.turns[i], texel = L / 512.0;
            // a long narrow footprint: several places along it, each as wide as it is narrow
            const int n = clamp(int(ceil(width / max(narrow, texel))), 1, 8);
            const float each = max(narrow, width / float(n));
            const float level = log2(max(each / texel, 1.0));
            float4 s = 0.0; float xy = 0.0; float2 sq = 0.0;
            for (int k = 0; k < 8; ++k) {
                if (k >= n) break;
                const float2 uv = turned(x + along * ((float(k) + 0.5) / float(n) - 0.5) * width, a) / L + 0.5 / 512.0;
                const float4 v = tile(p.tiles, int2(i, 1), uv, level), m = tile(p.tiles, int2(i, 0), uv, level);
                s += v; xy += m.w; sq += v.xy * v.xy;
            }
            s /= float(n); xy /= float(n); sq /= float(n);
            // lost to the copies: a share that grows with the level; and what the places differ among themselves
            const float share = smoothstep(0.0, 7.0, level);
            fine += p.left[i] * share + max(0.0, 0.5 * (sq.x + sq.y - dot(s.xy, s.xy)));
            up += back(s.xy, a);
            const float c = cos(a), z = sin(a);
            squeeze += float3(c * c * s.z + z * z * s.w - 2.0 * c * z * xy, z * z * s.z + c * c * s.w + 2.0 * c * z * xy,
                              c * z * (s.z - s.w) + (c * c - z * z) * xy);
        }
        fine += p.under;
    }

    static float3 sky(Params p, float3 d, float blur) {
        const float e = max(d.z, 0.0);
        const float3 clear = lerp(p.horizon, p.zenith, 1.0 - exp(-4.0 * (e + 0.15 * blur) / (1.0 + blur)));
        const float s = saturate(dot(d, p.sun));
        const float glow = 0.25 * pow(s, 8.0 / (1.0 + 4.0 * blur)) + 0.6 * pow(s, 90.0 / (1.0 + 30.0 * blur));
        return clear + p.sun_light * 0.018 * glow;
    }

    // The squeeze at a moment that lies `ago` moments back.
    static float3 squeezed(Params p, float2 x, int ago, float width) {
        float3 q = 0.0;
        for (int i = 0; i < 3; ++i) {
            const float L = p.lengths[i], a = p.turns[i];
            if (L <= 0.0 || width > L * 0.25) continue;
            const int level = clamp(int(log2(max(width * 256.0 / L, 1.0)) + 0.5), 0, 6), size = 256 >> level;
            const float2 g = frac(turned(x, a) / L) * float(size) - 0.5 + 0.5 / float(1 << level), w = frac(g);
            const int2 b = int2(floor(g)), corner = int2(ago * size, 1536 - (1536 >> level) + i * size);
            const int m = size - 1;
            const float4 s = lerp(lerp(p.past.Load(int3(corner + (b & m), 0)), p.past.Load(int3(corner + ((b + int2(1, 0)) & m), 0)), w.x),
                                  lerp(p.past.Load(int3(corner + ((b + int2(0, 1)) & m), 0)), p.past.Load(int3(corner + ((b + 1) & m), 0)), w.x), w.y);
            const float c = cos(a), z = sin(a);
            q += float3(c * c * s.x + z * z * s.y - 2.0 * c * z * s.z, z * z * s.x + c * c * s.y + 2.0 * c * z * s.z, c * z * (s.x - s.y) + (c * c - z * z) * s.z);
        }
        return q;
    }
    static float least(float3 q) { return 1.0 + 0.5 * (q.x + q.y) - sqrt(0.25 * (q.x - q.y) * (q.x - q.y) + q.z * q.z); }

    // How much of a place `width` wide is under foam: what folded at a moment before, thinner with its age. What is
    // finer than the place is known by its variance alone: the share of it that lies below the fold.
    static float foamed(Params p, float2 x, float width) {
        const int moments = 16;
        float lost = 0.0;
        for (int i = 0; i < 3; ++i) {
            const float L = p.lengths[i];
            if (L > 0.0) lost += p.lost[i] * smoothstep(-0.5, 5.5, log2(max(width * 256.0 / L, 1e-6)));
        }
        const float soft = sqrt(p.foam.y * p.foam.y + lost) * 1.6;
        float a = least(squeezed(p, x, 0, width)), b = least(squeezed(p, x, 1, width)), prev = a, all = 0.0;
        for (int m = 0; m < moments - 2; ++m) {
            const float c = least(squeezed(p, x, m + 2, width));
            for (int k = 0; k < 3; ++k) {
                const float w = float(k) / 3.0;
                const float v = a + w * (0.5 * (b - prev) + w * (prev - 2.5 * a + 2.0 * b - 0.5 * c + w * (1.5 * (a - b) + 0.5 * (c - prev))));
                const float age = p.clock.x + (float(m) - 1.0 + w) * p.clock.y;
                const float left = saturate(1.0 - age / (float(moments - 3) * p.clock.y)) * saturate(1.0 + age / (0.4 * p.clock.y));
                // A strong fold throws up much foam, which stays long; a slight one a little, gone at once.
                const float born = smoothstep(p.foam.x + soft, p.foam.x - 2.0 * soft, v);
                all = max(all, born * exp(-max(age, 0.0) / (p.foam.z * (0.15 + 1.35 * born * born))) * left);
            }
            prev = a; a = b; b = c;
        }
        return saturate(all);
    }

    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float3 ahead = normalize(p.look - p.eye);
        const float3 right = normalize(cross(ahead, float3(0.0, 0.0, 1.0))), above = cross(right, ahead);
        const float2 q = at.position / (0.5 * at.step * float(at.extent.y)) * p.opening;
        const float3 d = normalize(ahead + right * q.x + above * q.y);
        const float cone = 2.0 * p.opening / float(at.extent.y);
        const float3 air = sky(p, d, 0.0) + p.sun_light * 3.0 * smoothstep(0.99996, 0.99998, dot(d, p.sun));
        float3 seen = air;

        // Along the ray to the water.
        const float down = -d.z;
        float s = p.eye.z > p.top ? (down > 1e-5 ? (p.eye.z - p.top) / down : 1e9) : 0.0;
        const float end = down > 1e-5 ? (p.eye.z + p.top) / down : 1e9;
        const float farthest = min(end, 6e4);
        bool met = false;
        float last = s;
        if (s < farthest) {
            float gap = 0.0, gap0 = 1.0;
            for (int k = 0; k < 400; ++k) {
                const float3 w = p.eye + d * s;
                const float2 x = rest(p, w.xy, 0.5 * cone * s, 4);
                gap = w.z - moved(p, x, 0.5 * cone * s).z;
                if (gap < 0.0) { met = true; break; }
                last = s; gap0 = gap;
                s += max(max(gap * 1.5, 0.003 * s), 0.002);
                if (s > farthest) break;
            }
            if (met) {
                float lo = last, hi = s;
                for (int k = 0; k < 7; ++k) {
                    const float mid = 0.5 * (lo + hi);
                    const float3 w = p.eye + d * mid;
                    if (w.z < moved(p, rest(p, w.xy, 0.5 * cone * mid, 9), 0.5 * cone * mid).z) hi = mid; else lo = mid;
                }
                s = 0.5 * (lo + hi);
            } else if (down > 1e-5 && s > 6e4 * 0.0) { met = end < 6e4; s = min(p.eye.z / down, 6e4); }
        }
        if (met) {
            const float3 w = p.eye + d * s;
            const float narrow = cone * s;
            const float2 x = rest(p, w.xy, 0.5 * narrow, 10);
            const float2 along = normalize(d.xy);
            float2 up = 0.0; float3 squeeze = 0.0; float fine = 0.0;
            // how far a pixel reaches along the water, by the way the seen slope faces
            slopes(p, x, along, narrow, narrow, up, squeeze, fine);
            const float3 g = normalize(float3(-up / max(1.0 + 0.5 * (squeeze.x + squeeze.y), 0.2), 1.0));
            const float width = clamp(narrow / max(dot(g, -d), 0.12), narrow, 8.0 * narrow);
            up = 0.0; squeeze = 0.0; fine = 0.0;
            slopes(p, x, along, width, narrow, up, squeeze, fine);
            const float3 tx = float3(1.0 + squeeze.x, squeeze.z, up.x), ty = float3(squeeze.z, 1.0 + squeeze.y, up.y);
            float3 n = cross(tx, ty);
            n = n.z > 0.02 * length(n) ? normalize(n) : normalize(float3(n.xy, 0.02 * length(n)));
            const float3 v = -d;
            // a slope turned away from the eye isn't seen: lean it back
            const float nv0 = dot(n, v);
            if (nv0 < 0.02) n = normalize(n + v * (0.02 - nv0));
            const float nv = max(dot(n, v), 0.02);
            const float rough2 = max(fine, 1e-5), sigma = sqrt(rough2);

            // Mirrored sky: mean Fresnel over the slopes too fine to see (Bruneton 2010).
            const float fresnel = 0.02 + 0.98 * pow(1.0 - nv, 5.0 * exp(-2.69 * sigma)) / (1.0 + 22.7 * pow(sigma, 1.5));
            float3 r = reflect(d, n);
            r.z = abs(r.z) + 0.6 * sigma * (1.0 - abs(r.z));
            const float3 mirrored = sky(p, normalize(r), saturate(3.0 * sigma));
            // The sun in them.
            const float3 h = normalize(v + p.sun);
            const float hn = max(dot(h, n), 1e-3), t2 = (1.0 - hn * hn) / (hn * hn);
            const float lobe = exp(-t2 / (2.0 * rough2)) / (kTau * rough2 * hn * hn * hn * hn);
            const float hv = max(dot(h, v), 0.0);
            const float glint = (0.02 + 0.98 * pow(1.0 - hv, 5.0)) * lobe / (4.0 * max(nv, 0.05));

            // Light that comes back out of the water: from all depths, and through a crest before the sun.
            const float3 lift = moved(p, x, narrow);
            const float high = saturate(0.5 + 0.5 * lift.z / p.top);
            const float day = max(p.sun.z, 0.0);
            const float3 skylight = 0.5 * (p.zenith + p.horizon);
            const float3 deep = p.water * (skylight + p.sun_light * day * 0.3);
            const float through = pow(saturate(dot(d, normalize(float3(p.sun.xy, p.sun.z * 0.3)))), 3.0) * pow(high, 3.0) * saturate(0.4 + length(n.xy) * 1.5);
            const float3 crest = p.water * float3(1.2, 2.2, 1.6) * p.sun_light * 0.55 * through;
            float3 body = deep + crest;

            seen = lerp(body, mirrored, fresnel) + p.sun_light * glint * max(dot(n, p.sun), 0.0);

            // Foam: what folded a while ago, seen through its own drawing.
            const float covered = foamed(p, x, max(narrow, 0.35 * width));
            // Fresh foam is a sheet with small holes; as it thins the wind draws what is left into streaks.
            const float2 wind = float2(cos(p.wind), sin(p.wind));
            const float2 q2 = float2(dot(x, wind), dot(x, float2(-wind.y, wind.x)));
            const float size = p.foam.w * 8.0;
            const float detail = saturate(1.0 - log2(max(narrow / p.foam.w * 60.0, 1.0)) / 5.0);
            const float4 round = p.lace.SampleLevel(p.smooth, q2 / size, 0.0), large = p.lace.SampleLevel(p.smooth, q2 / (size * 3.7) + 0.37, 0.0);
            const float4 drawn_out = p.lace.SampleLevel(p.smooth, q2 / (size * float2(4.5, 1.3)) + 0.13, 0.0);
            const float4 lace = lerp(lerp(drawn_out, round, 0.45), round, smoothstep(0.1, 0.5, covered));
            const float rows = smoothstep(0.1, 0.75, 1.0 - drawn_out.x * 1.3) * smoothstep(0.0, 0.6, 1.1 - large.x);
            const float there = covered * lerp(lerp(1.0, 0.25 + 1.5 * rows, p.streaks), 1.0, smoothstep(0.35, 0.8, covered));
            const float drawn = saturate(1.02 - 0.75 * lace.x - 0.5 * lace.y - 0.3 * lace.z - 0.12 * large.x + 0.3 * (round.w - 0.5));
            const float hard = smoothstep(1.0 - there - 0.18, 1.0 - there + 0.22, drawn) * (0.55 + 0.45 * smoothstep(0.1, 0.6, there));
            const float white = covered < 0.003 ? 0.0 : lerp(covered * covered, hard, detail);
            const float3 lit = 0.85 / 3.14159 * (p.sun_light * max(dot(normalize(n + 0.4 * float3(0.0, 0.0, 1.0)), p.sun), 0.0) + 3.14159 * skylight * 0.8);
            // milk under it: bubbles that the crest has taken down
            body += covered * p.water * 1.5 * skylight;
            seen = lerp(seen + covered * 0.35 * p.water * (skylight * 3.0 + p.sun_light * day), lit, white);
            if (p.show > 0.5) seen = p.show < 1.5 ? n * 0.5 + 0.5 : p.show < 2.5 ? float3(covered) : float3(least(squeeze) * 0.5);
            const float clear = exp(-s / p.haze);
            if (p.show < 0.5) seen = lerp(sky(p, normalize(float3(d.xy, 0.02)), 0.1), seen, clear);
        }
        if (p.show > 0.5) return float4(max(seen, 0.0), 1.0);
        // a film's curve (Hable's shape by Narkowicz), white well above 1
        const float3 c = max(seen, 0.0) * 0.75;
        return float4(saturate(c * (2.51 * c + 0.03) / (c * (2.43 * c + 0.59) + 0.14)), 1.0);
    }
};
