// The sea's own shaders: tiles of waves by a Fourier transform, what folded a while ago, foam's drawing, and what water looks
// like. `sea.py` says which waves there are and hands these their numbers; nothing of it is known to the engine.
import palladion.shader;
// advice: off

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

// Foam is found and not remembered: how much less room the water took at `kMoments` moments, `every` seconds apart, along the way
// that its waves run (below 0 where it is drawn together; of several tiles it is their sum), by the tiles whose waves can fold.
// Water breaks in lines across a way, and not where waves that cross stand up in a point. Four moments go into a texel. A box for
// each four: a column of them, the newest first, a row for each of the three tiles; and where waves are asked for by hand, a row for
// theirs, along their own way, and one more for each of the three along that way too.
static const int kMoments = 16, kFolding = 4, kBox = 256, kFours = kMoments / 4;

struct Before : IDataPasses {
    struct Params {
        Field3<float2> one;
        Field3<float2> two;
        Field3<float2> three;
        Field3<float2> four;
        float2 sets[kSets];   // of the first three
        float2 asked[kSets];  // of the fourth: waves asked for by hand
        float4 lengths;
        float2 turns[4];
        float2 way, asked_way;
        float every;
        float depth;
        float chop;
    };
    typealias Texel = float4;
    static int passes(Params p, int2 extent) { return 1 + 2 * stages(kBox); }
    static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {
        const int2 box = int2(xy) / kBox, o_ = int2(xy) - box * kBox;
        const int tile = box.y & 3;
        const float length = p.lengths[tile];
        if (length <= 0.0) return 0.0;
        if (!pass.first) return transformed(kBox, pass.index - 1, o_, box * kBox, before);
        Lattice l;
        l.length = length; l.depth = p.depth; l.n = kBox;
        const float2 way = into(box.y < 3 ? p.way : p.asked_way, p.turns[tile]);
        float4 o = 0.0;
        for (int m = 0; m < 4; ++m) {
            const float later = -float(4 * box.x + m) * p.every;
            float2 k, even, odd;
            if (tile == 0) l.pair(p.one, o_, p.sets, later, k, even, odd);
            else if (tile == 1) l.pair(p.two, o_, p.sets, later, k, even, odd);
            else if (tile == 2) l.pair(p.three, o_, p.sets, later, k, even, odd);
            else l.pair(p.four, o_, p.asked, later, k, even, odd);
            // A wave asked for by hand breaks along its crest and not over all its back: it counts for less here. And so do the others
            // along its way, or two ways to break would make more foam of the same sea.
            const float along = dot(k, way) / max(sqrt(dot(way, way)), 1e-6);
            const float2 v = -even * ((box.y < 3 ? 1.0 : box.y == 3 ? 0.5 : 0.9) * p.chop * along * along / max(sqrt(dot(k, k)), 1e-6));
            o += m == 0 ? float4(v, 0.0, 0.0) : m == 1 ? float4(-v.y, v.x, 0.0, 0.0) : m == 2 ? float4(0.0, 0.0, v) : float4(0.0, 0.0, -v.y, v.x);
        }
        return o;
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

// What is drawn by chance is drawn by this and not by the seed of a pass, which another text of this file changes: a sea keeps
// its foam.
static const uint kDraws = 7u;

// Threads round cells of three sizes, and a fine grain; it repeats.
struct Lace : IDataTexel {
    struct Params { [Range(2, 32)] int cells; };
    typealias Texel = float4;
    static float walls(float2 uv, int cells, uint number) {
        const float2 at = uv * float(cells);
        const int2 q = int2(floor(at));
        float2 near = 9.0;
        for (int k = 0; k < 9; ++k) {
            const int2 c = q + int2(k % 3 - 1, k / 3 - 1);
            const int3 w = int3((c.x + cells) % cells, (c.y + cells) % cells, 0);
            const float2 d = float2(c) + 0.1 + 0.8 * float2(random(kDraws, number, w), random(kDraws, number + 1u, w)) - at;
            const float r = length(d);
            if (r < near.x) near = float2(r, near.x);
            else if (r < near.y) near.y = r;
        }
        return near.y - near.x;
    }
    static float cloud(float2 uv, int cells, uint number) {
        const float2 at = uv * float(cells);
        const int2 q = int2(floor(at));
        const float2 f = at - floor(at), t = f * f * (3.0 - 2.0 * f);
        float4 v;
        for (int k = 0; k < 4; ++k) v[k] = random(kDraws, number, int3((q.x + (k & 1)) % cells, (q.y + (k >> 1)) % cells, 0));
        return lerp(lerp(v.x, v.y, t.x), lerp(v.z, v.w, t.x), t.y);
    }
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float2 uv = (float2(xy) + 0.5) / float2(extent);
        const int n = max(p.cells, 2);
        const float2 bent = uv + 0.35 / float(n) * (float2(cloud(uv, 2 * n, 20u), cloud(uv, 2 * n, 21u)) - 0.5)
                               + 0.12 / float(n) * (float2(cloud(uv, 7 * n, 22u), cloud(uv, 7 * n, 23u)) - 0.5);
        const float a = walls(bent, n, 1u), b = walls(bent, n * 5 / 2, 3u), c = walls(bent, n * 6, 5u);
        return float4(a, b, c, cloud(uv, 24 * n, 30u) * 0.5 + cloud(uv, 48 * n, 31u) * 0.5);
    }
};

// ---- The sheet -------------------------------------------------------------------------------------------------------

// Which place of the sea a point (u, v) of the sheet is, both 0 to 1 (`sea.py` lays the sheet out by the same formula).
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

// ---- Where foam lies -------------------------------------------------------------------------------------------------

// What folded, as the shaders that ask are given it.
struct Folded {
    Tex2D past;             // BeforeCopies
    Sampler even;
    float2 turns[4];        // of the tiles that fold: the three, and that of the waves asked for by hand
    float4 lengths;
    float4 squeeze_lost[8]; // what copies halved 0 to 7 times have lost of the squeeze's variance
    float4 foam;            // where it begins, how soft, how long it stays (s), the size of its cells (m)
    float2 clock;           // seconds since the newest moment, seconds between two

    // Where a place lies in tile i, `width` wide.
    struct Place {
        float2 g;     // in texels of its copy
        int size, row;  // the copy's; 0: nothing is left of the tile's waves
    };
    int rows() { return lengths.w > 0.0 ? 7 : 3; }
    Place place(int i, float2 x, float width) {
        Place o;
        const float L = max(lengths[i], 1e-6);
        const int level = clamp(int(log2(max(width * float(kBox) / L, 1.0)) + 0.5), 0, 6);
        o.size = lengths[i] <= 0.0 || width > L * 0.25 ? 0 : kBox >> level;
        o.row = BeforeCopies.top(level, rows() * kBox) + i * o.size;
        o.g = frac(into(x, turns[i]) / L) * float(o.size) - 0.5 + 0.5 / float(1 << level);
        return o;
    }
    // How much less room it takes there, at the `four`th four moments.
    float4 squeezed(Place at, int four) {
        const int2 b = int2(floor(at.g)), corner = int2(four * at.size, at.row);
        const int m = at.size - 1;
        if (all(b >= 0) && all(b < m)) return past.SampleLevel(even, (float2(corner) + at.g + 0.5) / float2(kBox * int2(kFours, 2 * rows())), 0.0);
        const float2 w = at.g - float2(b);  // across a box's edge
        return lerp(lerp(past.Load(int3(corner + (b & m), 0)), past.Load(int3(corner + ((b + int2(1, 0)) & m), 0)), w.x),
                    lerp(past.Load(int3(corner + ((b + int2(0, 1)) & m), 0)), past.Load(int3(corner + ((b + 1) & m), 0)), w.x), w.y);
    }

    // How much foam lies on a place `width` wide, and how young it is: what folded at a moment before, thinner with its age. Of
    // folds narrower than the place the variance alone is known, and so the share of it that lies below the fold.
    float2 at(float2 x, float width) {
        // The tiles and the moments one by one in the program: a number that says which of them is meant makes the card keep them all in
        // memory.
        float lost = 0.0;
        [ForceUnroll] for (int i = 0; i < kFolding; ++i) {
            const float L = lengths[i];
            if (L <= 0.0) continue;
            const float level = clamp(log2(max(width * float(kBox) / L, 1.0)), 0.0, 7.0);
            const int a = min(int(level), 6);
            lost += lerp(squeeze_lost[a][i], squeeze_lost[a + 1][i], level - float(a));
        }
        const float soft = sqrt(foam.y * foam.y + lost) * 1.6;
        // How much less room there is along the way of the sea's own waves; and along that of a wave asked for by hand, if there is one.
        const bool asked = lengths.w > 0.0;
        float4 room[kFours], aslant[kFours];
        [ForceUnroll] for (int k = 0; k < kFours; ++k) room[k] = aslant[k] = 0.0;
        [ForceUnroll] for (int i = 0; i < kFolding; ++i) {
            Place at = place(i, x, width);
            if (at.size == 0) continue;
            if (i < 3) [ForceUnroll] for (int k = 0; k < kFours; ++k) room[k] += squeezed(at, k);
            if (!asked) continue;
            at.row += i < 3 ? 4 * at.size : 0;
            [ForceUnroll] for (int k = 0; k < kFours; ++k) aslant[k] += squeezed(at, k);
        }
        [ForceUnroll] for (int k = 0; k < kFours; ++k) room[k] = 1.0 + (asked ? min(room[k], aslant[k]) : room[k]);
        // Between two moments the curve below goes under both by up to a ninth of what the four about them differ by.
        const float4 low = min(min(room[0], room[1]), min(room[2], room[3])), high = max(max(room[0], room[1]), max(room[2], room[3]));
        const float least = min(min(low.x, low.y), min(low.z, low.w)), most = max(max(high.x, high.y), max(high.z, high.w));
        if (least - (most - least) / 9.0 >= foam.x + soft) return 0.0;
        float prev = 0.0, a = 0.0, b = 0.0;
        float2 all = 0.0;
        [ForceUnroll] for (int m = -2; m < kMoments - 2; ++m) {
            const float c = room[(m + 2) >> 2][(m + 2) & 3];
            for (int k = 0; k < 3 && m >= 0; ++k) {
                const float w = float(k) / 3.0;
                const float v = a + w * (0.5 * (b - prev) + w * (prev - 2.5 * a + 2.0 * b - 0.5 * c + w * (1.5 * (a - b) + 0.5 * (c - prev))));
                const float age = clock.x + (float(m) - 1.0 + w) * clock.y;
                const float left = saturate(1.0 - age / (float(kMoments - 3) * clock.y)) * saturate(1.0 + age / (0.4 * clock.y));
                // A strong fold throws up much foam, which stays long; a slight one a little, gone at once.
                const float born = smoothstep(foam.x + soft, foam.x - 2.0 * soft, v);
                const float now = born * exp(-max(age, 0.0) / (foam.z * (0.15 + 0.85 * born))) * left;
                if (now > all.x) all = float2(now, exp(-max(age, 0.0) / (0.25 * foam.z)));
            }
            prev = m == -2 ? c : a; a = m == -2 ? c : b; b = c;
        }
        return saturate(all);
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
        float2 adrift;      // how far a current has carried the waves
        float under;        // mean square slope of the waves that no tile holds
        // The sheet
        float2 foot, ahead;
        float4 looks, rows, within;
        float2 within_turn;
        // Light
        float3 body;        // what comes back out of the deep
        [Color] float3 through;
        float3 sun, sun_light;
        float top;          // about how high the highest crests are
        // Foam
        float4 foam;        // where it begins, how soft, how long it stays (s), the size of its cells (m)
        float4 squeeze_lost[8];
        float2 clock;       // as Folded has them
        float2 wind;        // which way it blows
        float streaks;      // how far it draws old foam out
        int shaped;         // 1: the sheet has a form of the author's own under the waves
        float2 cells;       // a column's and a row's share of the sheet
        float2 rain;        // how much of it falls, 0 to 1, and the seconds
        // What lies under clear water: how high (below 0), over the rectangle of the sheet, and its picture.
        Field2<float> ground;
        [Color] Tex2D bed;
        Sampler even;
        float3 clear;       // how much of each colour a metre of the water takes away; the first below 0: no ground is seen
        // The colours of one that is painted (PaintedWater), the deepest first and foam's last.
        [Color] float3 colors[8];
        float edges[8];
        float softness;
        int count;
        // The waves that things make (wakes.slang): what its tiles are, and those, a column for each scale, a row for each thing.
        Field2<float4> way, wake_moved, wake_slopes;
        Field2<float2> band;
        int wakes;
        // Its parts that are worked out as a liquid (splash.py): over the cells of each how high the water stands there, how much foam covers it and how young that
        // is; the middle and half the sides of each; its cell, and from which cell inwards from its sides its rim goes over into it, and to which.
        Field2<float3> top0, top1, top2, top3;
        float4 boxes[4];
        float3 rims[4];
        int splashes;
        int own;            // which of them this is; -1: the sheet
    };
    static const uint reads = kReadsUv | kAskedOnce;  // waves and threads finer than a pixel are in what it answers

    static float lostOf(Params p, int i, float level) {
        const float l = clamp(level, 0.0, 9.0);
        const int a = min(int(l), 8), k = i * 12 + a;
        return lerp(p.slope_lost[k >> 2][k & 3], p.slope_lost[k + 1 >> 2][k + 1 & 3], l - float(a));
    }
    static Field2<float4> movedOf(Params p, int i) { return i == 0 ? p.moved0 : i == 1 ? p.moved1 : i == 2 ? p.moved2 : i == 3 ? p.moved3 : p.moved4; }
    static Field2<float4> slopesOf(Params p, int i) { return i == 0 ? p.slopes0 : i == 1 ? p.slopes1 : i == 2 ? p.slopes2 : i == 3 ? p.slopes3 : p.slopes4; }

    // What the waves say of a place of the water, over the cell between `right` and `below`.
    struct Seen {
        float2 up;        // the slopes
        float3 squeeze;   // xx, yy, xy
        float3 lift;      // how far it is moved
        float fine;       // the mean square of the slopes that the cell doesn't show
    };
    static void add(Params p, int i, float2 x, float2 right, float2 below, inout Seen o) {
        const float L = p.lengths[i];
        const float2 turn = p.turns[i], at = into(x, turn), r = into(right, turn), d = into(below, turn);
        o.fine += lostOf(p, i, log2(max(sqrt(length(r) * length(d)) * 512.0 / L, 1.0)));
        if (min(length(r), length(d)) > 0.2 * L) return;  // nothing is left of its waves
        const FieldCell cell = slopesOf(p, i).cell(at, r, d);
        const float4 s = slopesOf(p, i).mean(cell, p.smooth);
        float4 m = 0.0;
        if (i < 2 || i == 4) m = movedOf(p, i).mean(cell, p.smooth);  // of short waves neither how high they are nor a squeeze aslant is seen
        o.up += back(s.xy, turn);
        o.lift += float3(back(m.xy, turn), m.z);
        const float c = turn.x, z = turn.y;
        o.squeeze += float3(c * c * s.z + z * z * s.w - 2.0 * c * z * m.w, z * z * s.z + c * c * s.w + 2.0 * c * z * m.w,
                            c * z * (s.z - s.w) + (c * c - z * z) * m.w);
    }

    // How far the water that is at rest at x is brought from there, by the waves of which a cell so wide knows.
    static float2 brought(Params p, float2 x, float wide) {
        float2 o = 0.0;
        for (int i = 0; i < 5; ++i) {
            const float L = p.lengths[i];
            if (L <= 0.0 || wide > 0.2 * L) continue;
            o += back(movedOf(p, i).mean(into(x, p.turns[i]), wide).xy, p.turns[i]);
        }
        return o;
    }

    // White water doesn't lie evenly: what stirred it left eddies as large as itself, which stay where they are in the water, and as the foam
    // goes it goes first between them.
    static float stirred(float strong, float2 x, float beam, uint number, float wide) {
        const float n = noise(17u + number, float3(x / (1.7 * beam), 0.0), wide / (1.7 * beam), 5);
        return saturate(1.25 * strong - 1.9 * (n - 0.5) * (1.15 - strong)) * smoothstep(0.0, 0.08, strong);
    }
    // What the things that go through it add to a place, and how much white water they have left there, and how young. The smallest
    // tile that a place is in says that best.
    static float2 wakes(Params p, float2 x, float2 right, float2 below, float3 seas, inout Seen o) {
        float2 white = 0.0;
        float3 squeeze = 0.0;
        for (int b = 0; b < clamp(p.wakes, 0, 8); ++b) {
            float2 left = 0.0;
            for (int s = 2; s >= 0; --s) {
                const float4 tile = p.way.sample(int2(0, 2 * (3 * b + s)));
                const float2 d = x - tile.xy;
                const float L = tile.z;
                if (L <= 0.0 || max(abs(d.x), abs(d.y)) >= 0.5 * L || min(length(right), length(below)) > 0.1 * L) continue;
                const float2 at = float2(float(s), float(b)) + 0.5 + d / L;
                const FieldCell cell = p.wake_slopes.cell(at, right / L, below / L);
                const float ends = smoothstep(0.5, 0.43, max(abs(d.x), abs(d.y)) / L);  // as `wakes.lift` has it
                const float4 up = ends * p.wake_slopes.mean(cell, p.smooth), m = ends * p.wake_moved.mean(cell, p.smooth);
                o.up += up.xy;
                o.lift += m.xyz;
                squeeze += float3(up.zw, m.w);
                const float inside = smoothstep(0.5, 0.42, max(abs(d.x), abs(d.y)) / L);
                left = lerp(left, p.band.mean(p.band.cell(at, right / L, below / L), p.smooth), inside);
            }
            if (left.x > 0.002) left.x = stirred(left.x, x, max(p.way.sample(int2(2, 6 * b)).y, 0.005), uint(b), max(length(right), length(below)));
            if (left.x > white.x) white = left;
        }
        o.squeeze += squeeze;
        // Where its waves, on those of the sea, draw the water together too far, they break.
        const float room = 1.0 + seas.x + seas.y + squeeze.x + squeeze.y, breaks = smoothstep(0.6, 0.35, room) * smoothstep(0.03, 0.15, -squeeze.x - squeeze.y);
        return breaks > white.x ? float2(breaks, 1.0) : white;
    }

    static Field2<float3> topOf(Params p, int i) { return i == 0 ? p.top0 : i == 1 ? p.top1 : i == 2 ? p.top2 : p.top3; }
    // How much a place of the scene is a part's, 0 where it is the sea's alone.
    static float isOf(Params p, int i, float2 at) {
        const float2 in_ = p.boxes[i].zw - abs(at - p.boxes[i].xy);
        return smoothstep(p.rims[i].y, p.rims[i].z, min(in_.x, in_.y) / p.rims[i].x);
    }
    // What was worked out of a place over so wide a cell: which way the water leans there, how much foam covers it, and how young that is.
    static float4 workedOut(Params p, int i, float2 at, float wide) {
        const Field2<float3> top = topOf(p, i);
        const float e = max(wide, p.rims[i].x);
        float4 o = 0.0;
        for (int j = 0; j < 4; ++j) {  // in a loop, since each place where a field is read makes the program longer
            const float2 to = float2(j == 0 ? 1.0 : j == 1 ? -1.0 : 0.0, j == 2 ? 1.0 : j == 3 ? -1.0 : 0.0);
            const float3 v = top.at(at + e * to);
            o += float4(to * v.x / (2.0 * e), 0.25 * v.yz);
        }
        return o;
    }
    static const float kKnown = 4.0;  // cells across the shortest waves of which a part's own cells know

    // How far into the foam a place lies, 0 at its edge: threads round cells of three sizes, which are the thinner the less there
    // is of it, so that old foam is lace.
    static float thick(Params p, float2 q, float covered, float level) {
        const float size = p.foam.w * 8.0;
        const float4 round = p.lace.SampleLevel(p.smooth, q / size, level);
        const float4 drawn_out = p.lace.SampleLevel(p.smooth, q / (size * float2(3.6, 1.2)) + 0.13, level);
        const float4 lace = lerp(round, drawn_out, 0.7 * p.streaks * smoothstep(0.75, 0.2, covered));
        const float grit = lerp(1.0, 0.3, smoothstep(0.35, 0.8, covered));  // fresh foam is whole: its holes are few, and large
        return 0.92 * covered - (0.5 * lace.x + 0.3 * lace.y + grit * (0.17 * lace.z + 0.12 * (lace.w - 0.5)));
    }

    // Rings that drops leave: the slopes at a place, of drops that fall one in a cell and a turn, at a place and a moment of its own.
    static float2 rings(Params p, float2 x) {
        float2 up = 0.0;
        for (int k = 0; k < 18; ++k) {
            const int layer = k / 9;
            const float cell = layer == 0 ? 0.21 : 0.13, turn = layer == 0 ? 0.7 : 0.45;
            const float2 at = x / cell + float(layer) * 0.37;
            const int2 c = int2(floor(at)) + int2(k % 3 - 1, (k / 3) % 3 - 1);
            const float lag = random(kDraws, 40u + uint(layer), int3(c, 0)), since = p.rain.y / turn + lag;
            const int n = int(floor(since));
            if (random(kDraws, 42u + uint(layer), int3(c, n)) > p.rain.x) continue;
            const float age = (since - float(n)) * turn;
            const float2 d = (at - float2(c) - 0.15 - 0.7 * float2(random(kDraws, 44u, int3(c, n)), random(kDraws, 45u, int3(c, n)))) * cell;
            const float r = length(d), far = r - 0.26 * age;
            up += d / max(r, 1e-4) * (0.55 * cos(330.0 * far) * exp(-900.0 * far * far - 5.0 * age) * smoothstep(0.0, 0.06, age));
            up += d * (90.0 * sin(70.0 * age) * exp(-9000.0 * r * r - 22.0 * age));  // where it fell the water goes down, and up again
        }
        return up;
    }

    // The bed under clear water, as light brings it up: bent where it goes in, dimmed by the way through, gathered by the waves.
    static float3 bedSeen(Params p, float2 x, float3 n, float3 toEye, float2 right, float2 below, float3 deep) {
        if (p.within.z <= 0.0) return deep;
        const float2 mid = p.within.xy, half = max(p.within.zw, 1e-3);
        const float3 in_ = refract(-toEye, n, 0.75);
        const float steep = max(-in_.z, 0.2);
        float2 at = x;
        float down = 0.0;
        for (int k = 0; k < 3; ++k) {
            down = max(-p.ground.mean(into(at - mid, p.within_turn), length(right) + length(below)), 0.0);
            at = x + in_.xy / steep * down;
        }
        const float2 own = into(at - mid, p.within_turn), uv = 0.5 + 0.5 * own / half;
        const float3 bed = p.bed.SampleGrad(p.even, float2(uv.x, 1.0 - uv.y), into(right, p.within_turn) * 0.5 / half, into(below, p.within_turn) * 0.5 / half).rgb;
        // Where the slopes draw together the light through them does: brighter there, darker between.
        const float e = max(0.12 + 0.06 * down, length(right) + length(below));
        float gathers = 0.0;
        for (int j = 0; j < 16; ++j) {  // in one loop, since each place where a field is read makes the program longer
            const int i = j >> 2, k = j & 1;
            const float L = p.lengths[i], to = (j & 2) != 0 ? -1.0 : 1.0;
            if (L <= 0.0 || e > 0.25 * L) continue;
            gathers += to * slopesOf(p, i).mean(into(at - p.adrift, p.turns[i]) + to * e * float2(1 - k, k), e)[k];
        }
        const float net = 1.0 / clamp(1.0 + 0.25 * down * gathers / (2.0 * e), 0.35, 2.5);
        const float3 way = exp(-p.clear * down * (1.0 / steep + 1.15));
        return lerp(deep, bed * lerp(1.0, net, saturate(down * 2.0)), way);
    }

    // What the water is at a place, whatever it is then drawn as.
    struct Here {
        float3 n;        // which way it faces, foam and all
        float fine;      // the mean square of the slopes that are not seen
        float3 deep;     // what comes up from under it
        float high;      // 0 in a deep trough, 1 on a high crest
        float2 foam;     // how much of the place it covers, and how thick it lies
        float2 covered;  // before it is drawn as lace, and how young
    };
    // `kSheet`: of the sheet, else of the skin of a part that is worked out. `kThings`: the waves of things that go through
    // it are in it; `kParts`: such parts are. These are constants and not asked of the fields, since a card keeps room for all that a program
    // could do, whether it does it or not.
    static Here here<let kSheet : bool, let kThings : bool, let kParts : bool>(Params p, MaterialPoint at) {
        const bool sheeted = kSheet, leans = !kSheet || p.shaped != 0;
        float2 stands, right, below, across, on;
        int which = p.own;    // which of the parts this place is of,
        float much = 1.0;   // and how much
        if (kSheet) {
            Sheet sheet;
            sheet.foot = p.foot; sheet.ahead = p.ahead; sheet.looks = p.looks; sheet.rows = p.rows; sheet.within = p.within; sheet.turn = p.within_turn;
            stands = sheet.place(at.uv), right = sheet.place(at.uv + at.uvX) - stands, below = sheet.place(at.uv + at.uvY) - stands;
            // With a form of the author's own under the waves, once more over the mesh's cell: what the mesh leans beyond that is the form's.
            across = p.shaped != 0 ? sheet.place(at.uv + float2(p.cells.x, 0.0)) - stands : right, on = p.shaped != 0 ? sheet.place(at.uv + float2(0.0, p.cells.y)) - stands : below;
            much = 0.0;
            if (kParts) [ForceUnroll] for (int i = 0; i < 4; ++i) {
                const float is_ = i < p.splashes ? isOf(p, i, at.position.xy) : 0.0;
                if (is_ > much) much = is_, which = i;
            }
        } else {
            // The water that is here is the one that waves have brought: where that is at rest.
            const float wide = kKnown * p.rims[p.own].x;
            right = at.positionX.xy * min(length(at.positionX) / max(length(at.positionX.xy), 1e-9), 8.0), below = at.positionY.xy * min(length(at.positionY) / max(length(at.positionY.xy), 1e-9), 8.0);
            across = float2(wide, 0.0), on = float2(0.0, wide);
            stands = at.position.xy;
            [loop] for (int turn = 0; turn < 3; ++turn) stands = at.position.xy - brought(p, stands - p.adrift, wide);
        }
        const float2 x = stands - p.adrift;  // among the waves
        Seen seen = {}, mesh = {}, coarse = {};
        float2 white = 0.0;
        if (kParts) {
            // What waves say over the pixel; over the cell that the mesh knows; and over that which a part's cells know. In one loop, as above.
            Seen all[3] = {}, made[2] = {};
            const float known = kKnown * p.rims[clamp(which, 0, 3)].x;
            const float2 rights[3] = { right, across, float2(known, 0.0) }, belows[3] = { below, on, float2(0.0, known) };
            const bool asked[3] = { true, leans, sheeted && much > 0.0 };
            for (int k = 0; k < 3; ++k) {
                if (!asked[k]) continue;
                for (int i = 0; i < 5; ++i)
                    if (p.lengths[i] > 0.0) add(p, i, x, rights[k], belows[k], all[k]);
                if (!kThings || p.wakes == 0 || much >= 1.0 || !sheeted || k == 2) continue;  // what is worked out has its own
                const float2 w = wakes(p, x, rights[k], belows[k], all[k].squeeze, made[k]);
                if (k == 0) white = w * (1.0 - much);
            }
            seen = all[0], mesh = all[1], coarse = all[2];
            seen.up += made[0].up * (1.0 - much), seen.squeeze += made[0].squeeze * (1.0 - much), seen.lift += made[0].lift * (1.0 - much);
            mesh.up += made[1].up, mesh.squeeze += made[1].squeeze;
        } else {
            for (int i = 0; i < 5; ++i)
                if (p.lengths[i] > 0.0) add(p, i, x, right, below, seen);
            for (int i = 0; i < 5 && leans; ++i)
                if (p.lengths[i] > 0.0) add(p, i, x, across, on, mesh);
            if (kThings) {
                Seen made = {};
                white = wakes(p, x, right, below, seen.squeeze, made);
                seen.up += made.up, seen.squeeze += made.squeeze, seen.lift += made.lift;
                if (leans) {
                    made = {};
                    wakes(p, x, across, on, mesh.squeeze, made);
                    mesh.up += made.up, mesh.squeeze += made.squeeze;
                }
            }
        }
        float2 up = seen.up;
        const float3 squeeze = seen.squeeze, lift = seen.lift;
        if (kParts && much > 0.0) {
            const float4 worked = workedOut(p, which, at.position.xy, max(length(right), length(below)));
            if (sheeted) up += much * (worked.xy * max(1.0 + 0.5 * (coarse.squeeze.x + coarse.squeeze.y), 0.2) - coarse.up);  // over the rim, in place of the sea's own
            white = max(white, worked.zw * float2(much, 1.0));
        }
        Here o;
        o.fine = seen.fine + p.under;
        const float narrow = min(length(right), length(below)), wide = max(length(right), length(below));
        if (p.rain.x > 0.0) {
            const float sharp = resolved(0.02, sqrt(narrow * wide));
            if (sharp > 0.0) up += rings(p, stands) * sharp;
            o.fine += 0.02 * p.rain.x * (1.0 - sharp * sharp);
        }
        if (sheeted && p.shaped != 0) {
            const float3 m = at.normal * (at.normal.z < 0.0 ? -1.0 : 1.0);
            up += clamp(-m.xy / max(m.z, 0.05), -8.0, 8.0) * max(1.0 + 0.5 * (mesh.squeeze.x + mesh.squeeze.y), 0.2) - mesh.up;
        }
        const float3 tx = float3(1.0 + squeeze.x, squeeze.z, up.x), ty = float3(squeeze.z, 1.0 + squeeze.y, up.y);
        float3 n = cross(tx, ty);
        n = n.z > 0.02 * length(n) ? normalize(n) : normalize(float3(n.xy, 0.02 * length(n)));
        // The skin of what was worked out stands any way there is: with the short waves on it that it knows nothing of.
        if (!sheeted) n = normalize(at.normal - float3(seen.up - mesh.up, 0.0) * max(at.normal.z, 0.0));
        const float facing = dot(n, at.toEye);
        if (facing < 0.02) n = normalize(n + at.toEye * (0.02 - facing));  // a slope turned away isn't seen
        o.n = n;
        o.high = saturate(0.5 + 0.5 * lift.z / p.top);  // of its waves: light comes through a crest, and what is thrown up is no crest of the sea's
        o.deep = p.clear.x < 0.0 ? p.body : bedSeen(p, stands, n, at.toEye, right, below, p.body);

        // Foam.
        o.foam = 0.0;
        o.covered = 0.0;
        if (p.foam.w > 0.0) {
            Folded f;
            f.past = p.past; f.even = p.even; f.squeeze_lost = p.squeeze_lost; f.foam = p.foam; f.clock = p.clock;
            f.lengths = float4(p.lengths[0], p.lengths[1], p.lengths[2], p.lengths[4]);
            f.turns = { p.turns[0], p.turns[1], p.turns[2], p.turns[4] };
            o.covered = f.at(x, max(narrow, 0.35 * wide));
        }
        const float2 q = float2(dot(x, p.wind), dot(x, float2(-p.wind.y, p.wind.x)));
        const float texel = p.foam.w * 8.0 / 2048.0;
        if (p.foam.w > 0.0) {  // what a storm has drawn out along itself, and no foam is the same all over
            const float level = log2(max(narrow / (4.5 * texel), 1.0));
            const float4 rows = p.lace.SampleLevel(p.smooth, q / (p.foam.w * float2(190.0, 14.0)) + 0.61, level), spots = p.lace.SampleLevel(p.smooth, q / (p.foam.w * 37.0) + 0.37, level);
            o.covered.x = max(o.covered.x * (1.12 - 0.5 * spots.y), 0.3 * p.streaks * smoothstep(0.3, 0.0, rows.x) * smoothstep(0.0, 0.5, spots.x) * (0.6 + 0.8 * spots.w));
            if (p.clear.x >= 0.0 && p.within.z > 0.0 && p.foam.x > -5.0) {  // where the ground comes up a wave has no water left to stand in
                const float under = lift.z - p.ground.mean(into(stands - p.within.xy, p.within_turn), narrow + wide);
                // Whole along the edge and on what comes in, behind them lace.
                const float breaks = smoothstep(0.35, 1.0, (max(lift.z, 0.0) + 0.06 * p.top) / max(under, 0.01 * p.top)) * (0.25 + 0.5 * o.high * o.high);
                const float surf = (max(breaks, 0.8 * smoothstep(0.1 * p.top, 0.0, under))) * (0.7 + 0.6 * spots.w - 0.4 * spots.y);
                if (surf > o.covered.x) o.covered = float2(surf, 0.4 + 0.6 * o.high);
            }
        }
        if ((kThings || kParts) && white.x > o.covered.x) o.covered = white;
        if (o.covered.x < 0.004) return o;
        // Seen from the side a pixel is a long strip of the water that lies over many threads: it is asked at places along the strip,
        // each as wide as its part, and an edge within a part is as soft as the part is wide.
        const float2 strip = length(right) > length(below) ? right : below, along = float2(dot(strip, p.wind), dot(strip, float2(-p.wind.y, p.wind.x)));
        const int parts = 1 + 2 * int(clamp(ceil(0.5 * (wide / max(narrow, 2.0 * texel) - 1.0)), 0.0, 3.0));
        const float part = max(narrow, wide / float(parts)), level = log2(max(part / texel, 1.0));
        const float e = max(1.5 * part, 0.03 * p.foam.w);
        const float detail = saturate(1.0 - log2(max(part / p.foam.w * 8.0, 1.0)) / 4.0);  // from far away its mean
        float t[9] = {};
        for (int i = 0; i < parts + 2 && detail > 0.0; ++i)
            t[i] = thick(p, q + (i < 2 ? float2(i == 0 ? e : 0.0, i == 1 ? e : 0.0) : along * ((float(i) - 1.5) / float(parts) - 0.5)), o.covered.x, level);
        const float2 rise = float2(t[0], t[1]) - t[2 + parts / 2];
        const float soft = 0.5 * length(rise) * part / e;
        float threads = 0.0, thickness = 0.0;
        for (int i = 2; i < parts + 2; ++i) {
            threads += smoothstep(-0.01 - soft, 0.13 + soft, t[i]) / float(parts);
            thickness += smoothstep(0.0, 0.5, t[i]) / float(parts);
        }
        const float share = lerp(o.covered.x * sqrt(o.covered.x), threads, detail);
        const float2 lean = (rise.x * p.wind + rise.y * float2(-p.wind.y, p.wind.x)) * (detail * 0.16 * p.foam.w * min(0.3 + p.foam.w, 1.0) / e);
        o.n = normalize(n + float3(-lean, 0.0) * share);
        o.fine = lerp(o.fine, 0.25, share);
        o.foam = float2(share, thickness * detail);
        return o;
    }

    static Material eval(Params p, MaterialPoint at) { return of<true, false, false>(p, at); }
    static Material of<let kSheet : bool, let kThings : bool, let kParts : bool>(Params p, MaterialPoint at) {
        const Here w = here<kSheet, kThings, kParts>(p, at);
        // Light that comes through a crest before the sun.
        const float against = saturate(dot(-at.toEye, normalize(float3(p.sun.xy, p.sun.z * 0.3))));
        const float3 lit = p.through * p.sun_light * (0.09 * against * against * against * w.high * w.high * w.high * saturate(0.4 + 1.5 * length(w.n.xy)));
        if (w.covered.x < 0.004) return metalRough(w.deep, 0.0, 0.05).withNormal(w.n, w.fine).emitting(lit);
        // What the crest took down with it: milk under and round the foam.
        const float3 under = lerp(w.deep, p.through * 0.42, saturate(1.3 * w.covered.x) * (0.3 + 0.5 * w.covered.y));
        const float3 colour = lerp(under, lerp(float3(0.34, 0.40, 0.41), 0.68, w.foam.y), w.foam.x * (0.72 + 0.28 * w.foam.y));
        return metalRough(colour, 0.0, lerp(0.05, 0.85, w.foam.x)).withNormal(w.n, w.fine).emitting(lit * (1.0 - w.foam.x));
    }
};

// The same water with the waves of things that go through it.
struct Stirred : ISurfaceMaterial {
    typealias Params = Water.Params;
    static const uint reads = kReadsUv | kAskedOnce;
    static Material eval(Params p, MaterialPoint at) { return Water.of<true, true, false>(p, at); }
};

// And with parts that are worked out as a liquid.
struct Worked : ISurfaceMaterial {
    typealias Params = Water.Params;
    static const uint reads = kReadsUv | kAskedOnce;
    static Material eval(Params p, MaterialPoint at) { return Water.of<true, true, true>(p, at); }
};

// Of that water the skin of a part that is worked out.
struct Splash : ISurfaceMaterial {
    typealias Params = Water.Params;
    static const uint reads = kAskedOnce;
    static Material eval(Params p, MaterialPoint at) { return Water.of<false, false, true>(p, at); }
};

// Water as a painter has it: his darkest colour where one looks into it, the lighter ones where it mirrors the sky or stands
// before the light, and the last for foam.
struct PaintedWater : IPaintedSurface {
    typealias Params = Water.Params;
    static const uint reads = kReadsUv | kAskedOnce;
    static const uint lamps = 0u;
    static float3 mixed(float3 a, float3 b, float t) { return linear(lerp(encoded(max(a, 0.0)), encoded(max(b, 0.0)), t)); }
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return of<true, false, false>(p, at, light); }
    static Answer of<let kSheet : bool, let kThings : bool, let kParts : bool>(Params p, MaterialPoint at, Arriving light) {
        const Water.Here w = Water.here<kSheet, kThings, kParts>(p, at);
        const int n = clamp(p.count, 2, 8);
        const float into_ = 1.0 - saturate(dot(w.n, at.toEye)), mirrors = into_ * into_;
        const float s = 0.05 + 0.6 * mirrors + 0.2 * (w.high - 0.5) + 0.3 * saturate(light.together.value) * light.open.value;
        const float width = p.softness + 0.8 * sqrt(max(w.fine, 0.0)) * into_;
        float3 c = p.colors[0];
        for (int k = 1; k < 8; ++k)
            if (k < n - 1) c = mixed(c, p.colors[k], smoothstep(p.edges[k - 1] - 0.5 * width, p.edges[k - 1] + 0.5 * width, s));
        return shown(mixed(c, p.colors[n - 1], smoothstep(0.35 - 0.5 * p.softness, 0.65 + 0.5 * p.softness, w.foam.x + 0.25 * w.foam.y)));
    }
};

struct PaintedStirred : IPaintedSurface {
    typealias Params = Water.Params;
    static const uint reads = kReadsUv | kAskedOnce;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return PaintedWater.of<true, true, false>(p, at, light); }
};

struct PaintedWorked : IPaintedSurface {
    typealias Params = Water.Params;
    static const uint reads = kReadsUv | kAskedOnce;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return PaintedWater.of<true, true, true>(p, at, light); }
};

struct PaintedSplash : IPaintedSurface {
    typealias Params = Water.Params;
    static const uint reads = kAskedOnce;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return PaintedWater.of<false, false, true>(p, at, light); }
};
