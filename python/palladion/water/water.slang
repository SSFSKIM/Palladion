// The sea's own shaders: tiles of waves by a Fourier transform, what folded a while ago, foam's drawing, and what water looks
// like. `sea.py` says which waves there are and hands these their numbers; nothing of it is known to the engine.
import palladion.shader;

static const float kG = 9.81, kCapillary = 7.4e-5, kTau = 6.2831853;

float2 times(float2 a, float2 b) { return float2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
float2 turnedBy(float phase) { return float2(cos(phase), sin(phase)); }
float2 into(float2 p, float2 turn) { return float2(turn.x * p.x + turn.y * p.y, -turn.y * p.x + turn.x * p.y); }  // turn: (cos, sin)
float2 back(float2 p, float2 turn) { return float2(turn.x * p.x - turn.y * p.y, turn.y * p.x + turn.x * p.y); }

// ---- A tile of waves -------------------------------------------------------------------------------------------------

// height = Re sum c(k) exp(i (k.x - w t)) over a lattice of n x n waves. c is a sum of up to kSets of waves, each with a weight
// and a time of its own: a sea that grows is on its way from one to the next, and a wave that is asked for by hand has its
// moment. Two real numbers go into one complex transform.
static const int kSets = 6;

struct Lattice {
    float length, depth;
    int n;
    float2 wave(int2 i) { return float2(i.x < n / 2 ? i.x : i.x - n, i.y < n / 2 ? i.y : i.y - n) * (kTau / length); }
    float2 at(Field3<float2> waves, int2 i, float2 k, float2 sets[kSets], float later) {
        const float q = max(length_(k), 1e-6);
        const float w = sqrt((kG * q + kCapillary * q * q * q) * tanh(min(q * depth, 50.0))) / kTau;
        float2 all = 0.0;
        for (int s = 0; s < kSets; ++s) {
            if (sets[s].x == 0.0) continue;
            const float turns = w * (sets[s].y + later);
            all += times(waves.sample(int3(i, s)), turnedBy(-kTau * (turns - floor(turns)))) * sets[s].x;
        }
        return all;
    }
    static float length_(float2 k) { return sqrt(dot(k, k)); }
    // c(k) joined with its mirrored wave, so that what comes out is a real number: `even` for a factor that is the same at k and
    // -k, `odd` for i times one that changes its sign.
    void pair(Field3<float2> waves, int2 i, float2 sets[kSets], float later, out float2 k, out float2 even, out float2 odd) {
        k = wave(i);
        const float2 a = at(waves, i, k, sets, later);
        const int2 j = int2((n - i.x) % n, (n - i.y) % n);
        const float2 b = at(waves, j, wave(j), sets, later);
        even = 0.5 * float2(a.x + b.x, a.y - b.y);
        odd = float2(-even.y, even.x);
    }
};

int stages(int n) { return n == 64 ? 2 : 3; }
void stage(int n, int s, out int radix, out int done) {  // 512 = 8 8 8, 256 = 4 8 8, 128 = 2 8 8, 64 = 8 8
    const int first = n == 256 ? 4 : n == 128 ? 2 : 8;
    radix = s == 0 ? first : 8;
    done = s == 0 ? 1 : s == 1 ? first : first * 8;
}
// One texel of one stage of the transform (Stockham's order), `box` being where the tile lies in the picture.
float4 transformed(int n, int turn, int2 o, int2 box, Texels<float4> before) {
    const int half = stages(n), s = turn % half;
    const bool across = turn < half;
    int radix, done;
    stage(n, s, radix, done);
    const int at = across ? o.x : o.y;
    const int within = at % (done * radix), j = at / (done * radix) * done + within % done;
    const float2 w = turnedBy(kTau * float(within) / float(done * radix));
    float2 phase = float2(1.0, 0.0);
    float4 sum = 0.0;
    for (int r = 0; r < 8; ++r) {
        if (r >= radix) break;
        const int from = j + r * (n / radix);
        const float4 v = before.load(box + (across ? int2(from, o.y) : int2(o.x, from)));
        sum += float4(times(v.xy, phase), times(v.zw, phase));
        phase = times(phase, w);
    }
    return sum;
}

// `what` 0: how far the water at a place is moved (x, y, up), and squeezed xy; 1: the slopes along x and y, squeezed xx, yy.
struct Waves : IDataPasses {
    struct Params {
        Field3<float2> waves;
        float2 sets[kSets];  // weight, time
        float length;
        float depth;
        float chop;
        [Range(0, 1)] int what;
    };
    typealias Texel = float4;
    static int passes(Params p, int2 extent) { return 1 + 2 * stages(extent.x); }
    static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {
        const int n = int(extent.x);
        const int2 o = int2(xy);
        if (!pass.first) return transformed(n, pass.index - 1, o, int2(0), before);
        Lattice l;
        l.length = p.length; l.depth = p.depth; l.n = n;
        float2 k, even, odd, a, b, c, d;
        l.pair(p.waves, o, p.sets, 0.0, k, even, odd);
        const float q = max(sqrt(dot(k, k)), 1e-6);
        if (p.what == 0) { a = odd * (p.chop * k.x / q); b = odd * (p.chop * k.y / q); c = even; d = -even * (p.chop * k.x * k.y / q); }
        else { a = odd * k.x; b = odd * k.y; c = -even * (p.chop * k.x * k.x / q); d = -even * (p.chop * k.y * k.y / q); }
        return float4(a + float2(-b.y, b.x), c + float2(-d.y, d.x));
    }
};

// ---- What folded before ----------------------------------------------------------------------------------------------

// Foam is found and not remembered: how much the water was squeezed (xx, yy, xy) at `kMoments` moments, `every` seconds apart,
// of the tiles whose waves can fold. A box for each: a column a moment, the newest first, a row a tile.
static const int kMoments = 16, kFolding = 4, kBox = 256;

struct Before : IDataPasses {
    struct Params {
        Field3<float2> one;
        Field3<float2> two;
        Field3<float2> three;
        Field3<float2> four;
        float2 sets[kSets];   // of the first three
        float2 asked[kSets];  // of the fourth: waves asked for by hand
        float4 lengths;
        float every;
        float depth;
        float chop;
    };
    typealias Texel = float4;
    static int passes(Params p, int2 extent) { return 1 + 2 * stages(kBox); }
    static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {
        const int2 box = int2(xy) / kBox, o = int2(xy) - box * kBox;
        const float length = p.lengths[clamp(box.y, 0, 3)];
        if (length <= 0.0) return 0.0;
        if (!pass.first) return transformed(kBox, pass.index - 1, o, box * kBox, before);
        Lattice l;
        l.length = length; l.depth = p.depth; l.n = kBox;
        const float later = -float(box.x) * p.every;
        float2 k, even, odd;
        if (box.y == 0) l.pair(p.one, o, p.sets, later, k, even, odd);
        else if (box.y == 1) l.pair(p.two, o, p.sets, later, k, even, odd);
        else if (box.y == 2) l.pair(p.three, o, p.sets, later, k, even, odd);
        else l.pair(p.four, o, p.asked, later, k, even, odd);
        const float q = max(sqrt(dot(k, k)), 1e-6);
        const float2 a = -even * (p.chop * k.x * k.x / q), b = -even * (p.chop * k.y * k.y / q), c = -even * (p.chop * k.x * k.y / q);
        return float4(a + float2(-b.y, b.x), c);
    }
};
// The boxes with their smaller copies: level l of all of them in rows of their own below, each half as large.
struct BeforeCopies : IDataPasses {
    struct Params { Tex2D boxes; };
    typealias Texel = float4;
    static int top(int l, int whole) { return 2 * whole - (2 * whole >> l); }
    static int passes(Params p, int2 extent) { return 7; }
    static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {
        const int2 q = int2(xy);
        const int l = pass.index, whole = int(extent.y) / 2;
        if (pass.first) return q.y < whole ? p.boxes.Load(int3(q, 0)) : float4(0.0);
        const int2 t = q - int2(0, top(l, whole));
        if (t.y < 0 || t.y >= (whole >> l) || t.x >= (int(extent.x) >> l)) return before.load(q);
        const int2 up = int2(0, top(l - 1, whole)) + 2 * t;
        return 0.25 * (before.load(up) + before.load(up + int2(1, 0)) + before.load(up + int2(0, 1)) + before.load(up + 1));
    }
};

// ---- Foam's drawing --------------------------------------------------------------------------------------------------

// Threads round cells of three sizes, and a fine grain; it repeats.
struct Lace : IDataTexel {
    struct Params { [Range(2, 32)] int cells; };
    typealias Texel = float4;
    static float walls(float2 uv, int cells, uint seed, uint number) {
        const float2 at = uv * float(cells);
        const int2 q = int2(floor(at));
        float2 near = 9.0;
        for (int k = 0; k < 9; ++k) {
            const int2 c = q + int2(k % 3 - 1, k / 3 - 1);
            const int3 w = int3((c.x + cells) % cells, (c.y + cells) % cells, 0);
            const float2 d = float2(c) + 0.1 + 0.8 * float2(random(seed, number, w), random(seed, number + 1u, w)) - at;
            const float r = length(d);
            if (r < near.x) near = float2(r, near.x);
            else if (r < near.y) near.y = r;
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
        return float4(a, b, c, cloud(uv, 24 * n, seed, 30u) * 0.5 + cloud(uv, 48 * n, seed, 31u) * 0.5);
    }
};

// ---- The sheet -------------------------------------------------------------------------------------------------------

// Which place of the sea a point (u, v) of the sheet is, both 0 to 1: rows and columns even in the picture (`sea.py` lays the
// sheet out by the same formula).
struct Sheet {
    float2 foot;     // under the camera
    float2 ahead;    // level, the way it looks; to the right is (ahead.y, -ahead.x)
    float4 looks;    // sine and cosine of how far down it looks; half the picture's width; the height that rows are laid out by
    float4 rows;     // the picture's height of the first row and of the last; how much flatter the last is seen; how far the sheet reaches past the picture
    float4 within;   // the middle and half the size of the water; a size of 0 is an open sea
    float2 turn;     // that rectangle's own x
    float2 place(float2 uv) {
        const float r = 1.0 + (sqrt(sqrt(max(rows.z, 0.0))) - 1.0) * uv.y;
        const float share = 1.0 - rows.z < 1e-3 ? uv.y : (1.0 - r * r * r * r) / (1.0 - rows.z);
        const float b = lerp(rows.x, rows.y, share), down = max(looks.x - b * looks.y, 1e-7);
        const float before = 1.0 - uv.y;
        const float far = looks.w * (looks.y + b * looks.x) / down - rows.w * before * before * before * before;
        const float aside = (2.0 * uv.x - 1.0) * (looks.z * looks.w / down + rows.w);
        const float2 x = foot + ahead * far + float2(ahead.y, -ahead.x) * aside;
        if (within.z <= 0.0) return x;
        const float2 own = into(x - within.xy, turn);
        return within.xy + back(clamp(own, -within.zw, within.zw), turn);
    }
};

// ---- What it looks like ----------------------------------------------------------------------------------------------

struct Water : ISurfaceMaterial {
    struct Params {
        Field2<float4> moved0, slopes0, moved1, slopes1, moved2, slopes2, moved3, slopes3, moved4, slopes4;
        Tex2D past, lace;
        Sampler smooth;
        float2 turns[5];    // cosine and sine
        float lengths[5];   // 0: no such tile
        float4 slope_lost[15];  // of each tile: what copies halved 0 to 9 times have lost of its mean square slope
        float4 squeeze_all;     // of the four that fold, the variance of the squeeze
        float under;        // mean square slope of the waves that no tile holds
        // The sheet
        float2 foot, ahead;
        float4 looks, rows, within;
        float2 within_turn;
        // Light
        [Color] float3 body;
        [Color] float3 through;
        float3 sun, sun_light;
        float top;          // about how high the highest crests are
        // Foam
        float4 foam;        // where it begins, how soft, how long it stays (s), the size of its cells (m)
        float2 clock;       // seconds since the newest moment, seconds between two
        float2 wind;        // which way it blows
        float streaks;      // how far it draws old foam out
        [Range(0, 9)] int show;
    };
    static const uint reads = kReadsUv;

    static float lostOf(Params p, int i, float level) {
        const float l = clamp(level, 0.0, 9.0);
        const int a = min(int(l), 8), k = i * 12 + a;
        return lerp(p.slope_lost[k >> 2][k & 3], p.slope_lost[k + 1 >> 2][k + 1 & 3], l - float(a));
    }
    static void tile(Params p, int i, Field2<float4> moved, Field2<float4> slopes, float2 x, float2 right, float2 below,
                     inout float2 up, inout float3 squeeze, inout float3 lift, inout float fine) {
        const float L = p.lengths[i];
        if (L <= 0.0) return;
        const float2 turn = p.turns[i], at = into(x, turn), r = into(right, turn), d = into(below, turn);
        const float4 s = slopes.mean(at, r, d), m = moved.mean(at, r, d);
        fine += lostOf(p, i, log2(max(sqrt(length(r) * length(d)) * 512.0 / L, 1.0)));
        up += back(s.xy, turn);
        lift += float3(back(m.xy, turn), m.z);
        const float c = turn.x, z = turn.y;
        squeeze += float3(c * c * s.z + z * z * s.w - 2.0 * c * z * m.w, z * z * s.z + c * c * s.w + 2.0 * c * z * m.w,
                          c * z * (s.z - s.w) + (c * c - z * z) * m.w);
    }

    // The squeeze a number of moments ago, over a place `width` wide.
    static float3 squeezed(Params p, float2 x, int ago, float width) {
        float3 q = 0.0;
        for (int i = 0; i < kFolding; ++i) {
            const int of = i == 3 ? 4 : i;
            const float L = p.lengths[of];
            if (L <= 0.0 || width > L * 0.25) continue;
            const float2 turn = p.turns[of];
            const int level = clamp(int(log2(max(width * float(kBox) / L, 1.0)) + 0.5), 0, 6), size = kBox >> level;
            const float2 g = frac(into(x, turn) / L) * float(size) - 0.5 + 0.5 / float(1 << level), w = frac(g);
            const int2 b = int2(floor(g)), corner = int2(ago * size, BeforeCopies.top(level, kFolding * kBox) + i * size);
            const int m = size - 1;
            const float4 s = lerp(lerp(p.past.Load(int3(corner + (b & m), 0)), p.past.Load(int3(corner + ((b + int2(1, 0)) & m), 0)), w.x),
                                  lerp(p.past.Load(int3(corner + ((b + int2(0, 1)) & m), 0)), p.past.Load(int3(corner + ((b + 1) & m), 0)), w.x), w.y);
            const float c = turn.x, z = turn.y;
            q += float3(c * c * s.x + z * z * s.y - 2.0 * c * z * s.z, z * z * s.x + c * c * s.y + 2.0 * c * z * s.z, c * z * (s.x - s.y) + (c * c - z * z) * s.z);
        }
        return q;
    }
    static float least(float3 q) { return 1.0 + 0.5 * (q.x + q.y) - sqrt(0.25 * (q.x - q.y) * (q.x - q.y) + q.z * q.z); }

    // How much foam lies on a place `width` wide, and how young it is: what folded at a moment before, thinner with its age. Of
    // folds narrower than the place the variance alone is known, and so the share of it that lies below the fold.
    static float2 foamed(Params p, float2 x, float width) {
        float lost = 0.0;
        for (int i = 0; i < kFolding; ++i) {
            const float L = p.lengths[i == 3 ? 4 : i];
            if (L > 0.0) lost += p.squeeze_all[i] * smoothstep(-0.5, 5.5, log2(max(width * float(kBox) / L, 1e-6)));
        }
        const float soft = sqrt(p.foam.y * p.foam.y + lost) * 1.6;
        float a = least(squeezed(p, x, 0, width)), b = least(squeezed(p, x, 1, width)), prev = a;
        float2 all = 0.0;
        for (int m = 0; m < kMoments - 2; ++m) {
            const float c = least(squeezed(p, x, m + 2, width));
            for (int k = 0; k < 3; ++k) {
                const float w = float(k) / 3.0;
                const float v = a + w * (0.5 * (b - prev) + w * (prev - 2.5 * a + 2.0 * b - 0.5 * c + w * (1.5 * (a - b) + 0.5 * (c - prev))));
                const float age = p.clock.x + (float(m) - 1.0 + w) * p.clock.y;
                const float left = saturate(1.0 - age / (float(kMoments - 3) * p.clock.y)) * saturate(1.0 + age / (0.4 * p.clock.y));
                // A strong fold throws up much foam, which stays long; a slight one a little, gone at once.
                const float born = smoothstep(p.foam.x + soft, p.foam.x - 2.0 * soft, v);
                const float now = born * exp(-max(age, 0.0) / (p.foam.z * (0.15 + 1.35 * born * born))) * left;
                if (now > all.x) all = float2(now, exp(-max(age, 0.0) / (0.25 * p.foam.z)));
            }
            prev = a; a = b; b = c;
        }
        return saturate(all);
    }

    // How thick the foam is at a place, 0 to about 1: its drawing, through which `covered` of the place shows.
    static float thick(Params p, float2 q, float covered, float young, float4 levels) {
        const float size = p.foam.w * 8.0;
        const float4 round = p.lace.SampleLevel(p.smooth, q / size, levels.x);
        const float4 drawn_out = p.lace.SampleLevel(p.smooth, q / (size * float2(4.5, 1.3)) + 0.13, levels.x);
        const float4 large = p.lace.SampleLevel(p.smooth, q / (size * 3.7) + 0.37, levels.y);
        const float4 lace = lerp(lerp(drawn_out, round, lerp(1.0, 0.45, p.streaks)), round, smoothstep(0.1, 0.5, covered));
        const float rows = smoothstep(0.1, 0.75, 1.0 - drawn_out.x * 1.3) * smoothstep(0.0, 0.6, 1.1 - large.x);
        const float there = covered * lerp(lerp(1.0, 0.25 + 1.5 * rows, p.streaks), 1.0, smoothstep(0.35, 0.8, covered));
        const float drawn = saturate(1.02 - 0.75 * lace.x - 0.5 * lace.y - 0.3 * lace.z - 0.12 * large.x + 0.3 * (round.w - 0.5));
        return (drawn - (1.0 - there)) / 0.4;
    }

    static Material eval(Params p, MaterialPoint at) {
        Sheet sheet;
        sheet.foot = p.foot; sheet.ahead = p.ahead; sheet.looks = p.looks; sheet.rows = p.rows; sheet.within = p.within; sheet.turn = p.within_turn;
        const float2 x = sheet.place(at.uv), right = sheet.place(at.uv + at.uvX) - x, below = sheet.place(at.uv + at.uvY) - x;
        float2 up = 0.0; float3 squeeze = 0.0, lift = 0.0; float fine = p.under;
        tile(p, 0, p.moved0, p.slopes0, x, right, below, up, squeeze, lift, fine);
        tile(p, 1, p.moved1, p.slopes1, x, right, below, up, squeeze, lift, fine);
        tile(p, 2, p.moved2, p.slopes2, x, right, below, up, squeeze, lift, fine);
        tile(p, 3, p.moved3, p.slopes3, x, right, below, up, squeeze, lift, fine);
        tile(p, 4, p.moved4, p.slopes4, x, right, below, up, squeeze, lift, fine);
        const float3 tx = float3(1.0 + squeeze.x, squeeze.z, up.x), ty = float3(squeeze.z, 1.0 + squeeze.y, up.y);
        float3 n = cross(tx, ty);
        n = n.z > 0.02 * length(n) ? normalize(n) : normalize(float3(n.xy, 0.02 * length(n)));
        const float facing = dot(n, at.toEye);
        if (facing < 0.02) n = normalize(n + at.toEye * (0.02 - facing));  // a slope turned away isn't seen

        // Light that comes through a crest before the sun.
        const float high = saturate(0.5 + 0.5 * lift.z / p.top);
        const float against = saturate(dot(-at.toEye, normalize(float3(p.sun.xy, p.sun.z * 0.3))));
        const float3 lit = p.through * p.sun_light * (0.16 * against * against * against * high * high * high * saturate(0.4 + 1.5 * length(n.xy)));

        // Foam.
        const float narrow = min(length(right), length(below)), wide = max(length(right), length(below));
        const float2 covered = p.foam.w > 0.0 ? foamed(p, x, max(narrow, 0.35 * wide)) : float2(0.0);
        Material water = metalRough(p.body, 0.0, 0.05);
        if (covered.x < 0.003) return water.withNormal(n, fine).emitting(lit);
        const float2 q = float2(dot(x, p.wind), dot(x, float2(-p.wind.y, p.wind.x)));
        const float texel = p.foam.w * 8.0 / 2048.0;
        const float4 levels = float4(log2(max(narrow / texel, 1.0)), log2(max(narrow / (3.7 * texel), 1.0)), 0.0, 0.0);
        const float e = max(1.5 * narrow, 0.02 * p.foam.w);
        const float t = thick(p, q, covered.x, covered.y, levels);
        const float2 rise = float2(thick(p, q + float2(e, 0.0), covered.x, covered.y, levels), thick(p, q + float2(0.0, e), covered.x, covered.y, levels)) - t;
        const float detail = saturate(1.0 - log2(max(narrow / p.foam.w * 60.0, 1.0)) / 5.0);
        const float share = lerp(covered.x * covered.x, smoothstep(0.0, 0.55, t), detail);
        const float2 lean = (rise.x * p.wind + rise.y * float2(-p.wind.y, p.wind.x)) * (detail * 0.05 * p.foam.w / e);
        const float3 bumped = normalize(n + float3(-lean, 0.0) * smoothstep(0.0, 0.3, share));
        // What the crest took down with it: milk under and round the foam.
        const float milk = saturate(covered.x * (0.35 + 0.65 * covered.y)) * 0.5;
        const float3 under = lerp(p.body, p.through * 0.45, milk);
        const float3 white = 0.62 + 0.3 * smoothstep(0.3, 1.2, t);
        const float3 colour = lerp(under, lerp(p.through, white, 0.35 + 0.65 * smoothstep(0.1, 0.7, share)), share);
        return metalRough(colour, 0.0, lerp(0.05, 0.9, share)).withNormal(bumped, lerp(fine, 0.3, share)).emitting(lit * (1.0 - share));
    }
};
