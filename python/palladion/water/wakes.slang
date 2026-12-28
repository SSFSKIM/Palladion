// Waves that things make as they go through water, fall into it or come out of it: the whole way that a thing has come, summed as
// waves (docs/doperpowers/specs/2026-12-28-wakes-and-splashes.md). `wakes.py` says which things there are.
//
// What lies in water holds away as much as it weighs. As it goes on, water is lifted before it and let go behind it, and each such
// lift runs out as rings, every length at its own speed. So a wave of number k and frequency w is, with S(k) the thing's form under
// water, X(s) where it was, tau how long ago that is and T how long such a wave lasts,
//     c(k) = integral of exp(-(i w + 1/T) tau) d/ds [S(k) exp(-i k.X(s))] ds,        height = Re sum c(k) exp(i k.x),
// a sum over pieces of the way in which it goes evenly, each worked out exactly; a thing that lies still makes none. Three tiles of waves go with a thing: a small one for
// what is short and near it, a large one for the far end of its wake, one between. Of each wave its group is followed: a tile has
// it for as long as that is in the tile, so nothing comes round, and what leaves a smaller tile goes on in the next.
import palladion.shader;
// advice: off

static const float kG = 9.81, kCapillary = 7.4e-5, kTau = 6.2831853;
static const int kMost = 8;        // things
static const int kScales = 3;      // tiles of each
static const int kMarks = 144;     // moments of its way
static const int kHead = 3;        // texels in front of those
static const int kTile = 512;      // texels a side
static const float kSlack = 0.2;   // of a tile's half: its soft rim

float2 times(float2 a, float2 b) { return float2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
float2 turnedBy(float phase) { return float2(cos(phase), sin(phase)); }

// ---- The way of each thing --------------------------------------------------------------------------------------------

// How far back its way is one.
struct Begun : IDataTexel {
    struct Params {
        Field2<float3> place;
        float4 bodies[kMost];
        float seconds;
    };
    typealias Texel = float;
    static const int kSteps = 4096;

    // Of each thing the moment from which on its way is one: the film's start, or the last time that it was put elsewhere at once.
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const int b = min(int(xy.x), kMost - 1);
        const float step = p.place.step.x, reach = max(max(p.bodies[b].x, p.bodies[b].y), 0.01);
        const int last = int(ceil(p.seconds / step));
        const float most = min(20.0 * sqrt(kG * reach), 100.0) * step;  // further in one step no such thing goes
        float3 here = p.place.sample(int2(last, b));
        for (int i = 0; i < kSteps; ++i) {
            if (last - i <= 0) break;
            const float3 before = p.place.sample(int2(last - i - 1, b));
            if (length(here.xy - before.xy) > most) return min(float(last - i) * step, p.seconds);
            here = before;
        }
        return 0.0;
    }
};

// Two rows for each tile of each thing: what the tile is, in front, and the moments of the way that it is summed over, the
// newest first. In front: (middle of the tile, its side in metres or 0 for none, how far back it goes in seconds), (where the thing is, how fast
// it goes, seconds between two moments), (the moment from which on its way is one, half its breadth, 0, 0). A moment: (where it was from the tile's middle, how deep its lower end lay, how long ago), and below (which way it
// was turned, how much of it counts, 0).
struct Way : IDataTexel {
    struct Params {
        Tex2D begun;
        Field2<float3> place;   // over the film's seconds, from thing to thing: x, y, how deep its lower end lies
        Field2<float2> facing;  // which way its length runs
        float4 bodies[kMost];   // half its length and its breadth, how high it is, how much it makes (1: as much as it weighs)
        float seconds;
    };
    typealias Texel = float4;

    static float3 placeAt(Params p, float s, int b) { return p.place.at(float2(max(s, 0.0), float(b))); }

    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const int row = int(xy.y), b = row / (2 * kScales), scale = (row / 2) % kScales, below = row & 1;
        const float4 body = p.bodies[b];
        if (body.w <= 0.0) return 0.0;
        const float now = p.seconds, reach = max(max(body.x, body.y), 0.01);
        const float from = p.begun.Load(int3(b, 0, 0)).x;
        // Before that it came along as it went then.
        const float step = p.place.step.x;
        const float3 first = placeAt(p, from, b);
        const float2 speed = (placeAt(p, from + step, b).xy - first.xy) / step;
        const float3 here = placeAt(p, now, b);
        // How fast it goes through the water, of late: the fastest counts most, since that made the longest waves.
        float fast = 0.0, all = 0.0;
        for (int i = 0; i < 48; ++i) {
            const float s = now - 0.75 * float(i), w = exp(-0.75 * float(i) / 12.0);
            const float2 v = s <= from ? speed : (placeAt(p, s, b).xy - placeAt(p, max(s - 0.1, from), b).xy) / max(s - max(s - 0.1, from), 1e-3);
            const float q = placeAt(p, max(s, from), b).z > 0.0 ? dot(v, v) : 0.0;  // in the air it makes none
            fast += w * q * q;
            all += w;
        }
        fast = sqrt(sqrt(fast / all));
        // The tiles: round the thing, by how large it is; as far as its wake is seen, by the waves that go along with it.
        const float least = max(10.0 * reach, 2.0), longest = max(max(12.0 * kTau * fast * fast / kG, 26.0 * reach), 6.0);
        const float ratio = longest / least;
        const float L = scale == 0 ? least : scale == 2 ? longest : ratio > 7.0 ? sqrt(least * longest) : 0.0;
        if (L <= 0.0) return 0.0;
        const float back = min(min(1.8 * L / max(fast, 1e-3), 2.0 * L), 45.0 * sqrt(max(reach, 0.05)));
        const float every = back / float(kMarks - 2);
        // The middle lies behind the thing, on the way that it came.
        float2 mean = 0.0;
        for (int i = 0; i < 12; ++i) {
            const float s = now - min(L / max(fast, 1e-3), back) * (float(i) + 0.5) / 12.0;
            mean += (s < from ? first.xy + speed * (s - from) : placeAt(p, s, b).xy) - here.xy;
        }
        mean /= 12.0;
        // Before it the inner ones go on for as long as the water there still stands up to it, some two of its lengths.
        const float2 middle = here.xy + mean * min(1.0, (scale == kScales - 1 ? 0.34 : 0.22) * L / max(length(mean), 1e-6));

        const int j = int(xy.x) - kHead;
        if (j < 0) {
            if (below != 0) return 0.0;
            return j == -kHead ? float4(middle, L, back) : j == 1 - kHead ? float4(here.xy, fast, every) : float4(from, max(min(body.x, body.y), 0.005), 0.0, 0.0);
        }
        // The moments lie still in time, all but the newest, so a thing that falls in between two is there between the same two ever after.
        const float s = j == 0 ? now : (floor(now / every) - float(j - 1)) * every, tau = now - s;
        const bool was = s >= from;
        if (below != 0) {
            const float2 way = p.facing.at(float2(max(s, from), float(b)));
            return float4(way / max(length(way), 1e-6), smoothstep(1.0, 0.75, tau / back), 0.0);
        }
        const float3 at = placeAt(p, max(s, from), b);
        return float4((was ? at.xy : first.xy + speed * (s - from)) - middle, at.z, tau);
    }
};

// ---- Its waves -------------------------------------------------------------------------------------------------------

struct Sums : IDataTexel {
    struct Params {
        Field2<float4> way;
        float4 bodies[kMost];
        float depth;
    };
    typealias Texel = float2;

    // The sum of 1 - u^2 times exp(-i q u) over -1 to 1: a hull's lines.
    static float lines(float q) {
        q = abs(q);
        if (q < 0.05) return 4.0 / 3.0 - 0.4 * q * q * (1.0 / 3.0);
        return 4.0 * (sin(q) - q * cos(q)) / (q * q * q);
    }
    static float rim(float at) { return smoothstep(1.0, 1.0 - kSlack, at); }

    struct Tile { float2 middle; float side, back; };
    static Tile tile(Params p, int b, int s) {
        const float4 t = p.way.sample(int2(0, 2 * (kScales * b + s)));
        Tile o;
        o.middle = t.xy; o.side = t.z; o.back = t.w;
        return o;
    }
    // Which waves a tile can hold: long ones have room in it, short ones two texels and more.
    static float holds(float side, float k, bool longest) {
        const float most = 0.5 * kTau * float(kTile) / side;
        return (longest ? 1.0 : smoothstep(1.6, 3.2, k * side / kTau)) * smoothstep(0.92, 0.72, k / most);
    }

    // S(k) at a moment (Way's two rows). From how deep its top lies to how deep its lower end does: what is deep lifts long waves alone.
    static float form(float4 at, float4 more, float4 body, float2 k, float q) {
        if (at.z <= 0.0) return 0.0;
        const float top = max(at.z - body.z, 0.0), thick = min(at.z, body.z), a = q * thick;
        const float down = exp(-q * top) * (a < 0.02 ? thick : (1.0 - exp(-a)) / q);
        return body.w * down * body.x * body.y * lines((k.x * more.x + k.y * more.y) * body.x) * lines((k.y * more.x - k.x * more.y) * body.y);
    }

    static float2 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const int b = int(xy.y) / kTile, scale = int(xy.x) / kTile;
        const float4 body = p.bodies[b];
        if (body.w <= 0.0) return 0.0;
        const Tile own = tile(p, b, scale);
        if (own.side <= 0.0) return 0.0;
        const int2 i = int2(xy) - kTile * int2(scale, b);
        if (all(i == 0)) return 0.0;
        const float2 k = float2(i.x < kTile / 2 ? i.x : i.x - kTile, i.y < kTile / 2 ? i.y : i.y - kTile) * (kTau / own.side);
        const float q = length(k), kept = holds(own.side, q, scale == kScales - 1);
        if (kept <= 0.0) return 0.0;
        const float deep = min(q * p.depth, 50.0), slow = tanh(deep);
        const float w = sqrt((kG * q + kCapillary * q * q * q) * slow);
        const float runs = ((kG + 3.0 * kCapillary * q * q) * slow + (kG * q + kCapillary * q * q * q) * p.depth * (1.0 - slow * slow)) / (2.0 * w);
        const float2 along = k / q;
        const float dies = 0.006 * w + 2e-4 * q * q;
        // The smaller tiles inside, whose waves this one leaves to them.
        Tile inner[2];
        float has[2];
        [ForceUnroll] for (int s = 0; s < 2; ++s) {
            inner[s] = tile(p, b, s);
            has[s] = s < scale && inner[s].side > 0.0 ? holds(inner[s].side, q, false) : 0.0;
        }

        const int row = 2 * (kScales * b + scale);
        // From the newest moment back; of the one before (the newer): its two rows, its form, how much of the wave counts here, and its turn.
        float2 sum = 0.0, turnedWas = 0.0;
        float4 atWas = 0.0, moreWas = 0.0;
        float was = 0.0, muchWas = 0.0, phase = 0.0;
        bool known = false;
        for (int j = 0; j < kMarks; ++j) {
            const float4 at = p.way.sample(int2(kHead + j, row)), more = p.way.sample(int2(kHead + j, row + 1));
            const float tau = at.w;
            const float2 group = at.xy + along * (runs * tau);
            float much = kept * more.z * rim(max(abs(group.x), abs(group.y)) / (0.5 * own.side));
            [ForceUnroll] for (int s = 0; s < 2; ++s) {
                if (has[s] <= 0.0) continue;
                const float2 d = abs(group + own.middle - inner[s].middle);
                much *= 1.0 - has[s] * rim(max(d.x, d.y) / (0.5 * inner[s].side));
            }
            const float turn = -dot(k, at.xy) - w * tau;  // of exp(-i k.X - i w tau)
            const float2 turned = turnedBy(turn) * exp(-dies * tau);
            // Only what changes lifts water: d/ds [S exp(-i k.X)], in which neither how much of the wave counts here nor how it dies has a part.
            const bool counts = much > 0.0 || muchWas > 0.0, lies = counts && (at.z > 0.0 || atWas.z > 0.0);
            float is = 0.0;
            if (j > 0 && lies) {
                if (!known) was = form(atWas, moreWas, body, k, q);
                is = form(at, more, body, k, q);
                // From the older end (here) to the newer (was): the form, the place and how much counts run evenly, and so does the exponent, by `rises`.
                const float h = tau - atWas.w;
                const float2 rises = float2(dies * h, phase - turn), start = turned, end = turnedWas;
                float2 whole, half, third;  // the integrals of exp over the piece, of its share u times it, and of u u times it
                if (dot(rises, rises) < 0.04) {
                    const float2 two = times(rises, rises), three = times(two, rises);
                    whole = times(start, float2(1.0, 0.0) + 0.5 * rises + two / 6.0 + three / 24.0);
                    half = times(start, float2(0.5, 0.0) + rises / 3.0 + two / 8.0 + three / 30.0);
                    third = times(start, float2(1.0 / 3.0, 0.0) + rises / 4.0 + two / 10.0 + three / 36.0);
                } else {
                    const float2 by = float2(rises.x, -rises.y) / dot(rises, rises);  // 1 / rises
                    whole = times(end - start, by);
                    half = times(end - whole, by);
                    third = times(end - 2.0 * half, by);
                }
                const float grows = was - is, more_ = muchWas - much;
                const float2 goes = float2(0.0, -dot(k, atWas.xy - at.xy));  // -i k.(how far it goes)
                const float2 first = float2(grows, 0.0) + goes * is, then = goes * grows;
                sum += much * times(first, whole) + times(much * then + more_ * first, half) + more_ * times(then, third);
            }
            known = j > 0 && lies;
            was = is; muchWas = much; atWas = at; moreWas = more; phase = turn; turnedWas = turned;
        }
        // Over the lattice's cell; and the tile's middle stands in the middle of its picture.
        return sum * (((i.x + i.y) & 1) != 0 ? -1.0 : 1.0) / (own.side * own.side);
    }
};

// ---- The tiles of all -------------------------------------------------------------------------------------------------

void stage(int s, out int radix, out int done) { radix = 8; done = s == 0 ? 1 : s == 1 ? 8 : 64; }

// `what` 0: how far the water at a place is moved (x, y, up), and squeezed xy; 1: the slopes along x and y, squeezed xx, yy. A column
// of tiles for each scale, a row for each thing.
struct Wakes : IDataPasses {
    struct Params {
        Tex2D sums;
        Field2<float4> way;
        float chop;
        [Range(0, 1)] int what;
    };
    typealias Texel = float4;
    static int passes(Params p, int2 extent) { return 7; }
    static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {
        const int2 cell = int2(xy) / kTile, box = cell * kTile, o = int2(xy) - box;
        const float side = p.way.sample(int2(0, 2 * (kScales * cell.y + cell.x))).z;
        if (side <= 0.0) return 0.0;
        if (!pass.first) {
            const int t = pass.index - 1;
            const bool across = t < 3;
            int radix, done;
            stage(t % 3, radix, done);
            const int at = across ? o.x : o.y;
            const int within = at % (done * radix), j = at / (done * radix) * done + within % done;
            const float2 w = turnedBy(kTau * float(within) / float(done * radix));
            float2 phase = float2(1.0, 0.0);
            float4 sum = 0.0;
            for (int r = 0; r < 8; ++r) {
                const int from = j + r * (kTile / radix);
                const float4 v = before.load(box + (across ? int2(from, o.y) : int2(o.x, from)));
                sum += float4(times(v.xy, phase), times(v.zw, phase));
                phase = times(phase, w);
            }
            return sum;
        }
        const float2 k = float2(o.x < kTile / 2 ? o.x : o.x - kTile, o.y < kTile / 2 ? o.y : o.y - kTile) * (kTau / side);
        const float2 a1 = p.sums.Load(int3(box + o, 0)).xy, b1 = p.sums.Load(int3(box + int2((kTile - o.x) % kTile, (kTile - o.y) % kTile), 0)).xy;
        const float2 even = 0.5 * float2(a1.x + b1.x, a1.y - b1.y), odd = float2(-even.y, even.x);
        const float q = max(length(k), 1e-6);
        float2 a, b, c, d;
        if (p.what == 0) { a = odd * (p.chop * k.x / q); b = odd * (p.chop * k.y / q); c = even; d = -even * (p.chop * k.x * k.y / q); }
        else { a = odd * k.x; b = odd * k.y; c = -even * (p.chop * k.x * k.x / q); d = -even * (p.chop * k.y * k.y / q); }
        return float4(a + float2(-b.y, b.x), c + float2(-d.y, d.x));
    }
};

// ---- The band behind ---------------------------------------------------------------------------------------------------

// White water: how much there still is at a place, and how young it is; laid out as the tiles are. Three things make it. A hull and its
// screw leave a band behind the stern, that widens as it stirs on. The crest that stands off its bow breaks for as long as it is steep,
// and leaves what it broke behind it, beside the hull. And what falls in, or comes up, leaves a round patch. How
// it lies there in patches is the material's to say (water.slang: `stirred`).
struct Band : IDataTexel {
    struct Params {
        Field2<float4> way;
        float4 bodies[kMost];
    };
    typealias Texel = float2;
    static float2 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const int n = int(extent.x) / kScales, b = int(xy.y) / n, scale = int(xy.x) / n, row = 2 * (kScales * b + scale);
        const float4 body = p.bodies[b], head = p.way.sample(int2(0, row));
        if (body.w <= 0.0 || head.z <= 0.0) return 0.0;
        const float2 x = (float2(int2(xy) - n * int2(scale, b)) / float(n) - 0.5) * head.z;
        const float2 in = abs(x) / (0.5 * head.z);
        if (max(in.x, in.y) >= 1.0) return 0.0;
        const float reach = max(max(body.x, body.y), 0.01), beam = max(min(body.x, body.y), 0.005), lasts = 3.0 + 3.0 * sqrt(2.0 * reach);
        float2 most = 0.0;  // how strong it is, how young
        float4 newer = p.way.sample(int2(kHead, row));
        bool first = true;
        for (int j = 1; j < kMarks; ++j) {
            const float4 older = p.way.sample(int2(kHead + j, row));
            const float2 piece = older.xy - newer.xy;
            const float h = older.w - newer.w, far = length(piece);
            const float ends = smoothstep(1.0, 0.8, newer.w / head.w);
            if (h > 1e-4 && far > 1e-5) {
                // Before the newest place lies the front half of the hull.
                const float u = clamp(dot(x - newer.xy, piece) / (far * far), first ? -reach / far : 0.0, 1.0);
                const float fast = far / h, gone = (newer.w + u * h) * fast, off = length(x - newer.xy - u * piece);
                // A hull that goes fast for its length throws up much; and a small slow one none.
                const float froude = fast / sqrt(2.0 * kG * reach), wet = ends * smoothstep(0.0, 0.2 * body.z, newer.z) * exp(-2.0 * max(newer.z - body.z, 0.0) / beam);  // and one that is under water altogether throws up less, the deeper it goes
                const float behind = gone - 0.8 * reach, since = gone + reach;
                if (behind > 0.0) {
                    const float wide = beam * (0.8 + 0.4 * pow(behind / (2.0 * reach), 0.45));
                    const float left = wet * smoothstep(0.12, 0.5, froude) * smoothstep(0.8, 3.0, fast) * exp(-behind / (fast * lasts)) * (0.6 + 0.4 * exp(-behind / (3.0 * reach))) * smoothstep(1.35, 0.35, off / wide);
                    if (left > most.x) most = float2(left, exp(-3.0 * behind / (fast * lasts)));
                }
                // The crest goes outwards as the hull goes on; it passed here when the bow was `passed` away.
                const float passed = max(off - beam * smoothstep(0.0, 0.7 * reach, since), 0.0) / 0.24, after = since - passed;
                if (after > 0.0) {
                    const float left = wet * smoothstep(0.18, 0.5, froude) * smoothstep(1.2, 4.0, fast) * exp(-passed / (1.3 * reach)) * exp(-after / (fast * 0.3 * lasts)) * smoothstep(0.0, 0.15 * beam, after * 0.24);
                    if (left > most.x) most = float2(left, exp(-3.0 * after / (fast * lasts)));
                }
            }
            // It comes to the water, or out of it.
            const float falls = abs(newer.z - older.z) / max(h, 1e-4);
            if (h > 1e-4 && (newer.z > 0.0) != (older.z > 0.0) && falls > 1.0) {
                const float age = max(newer.w, 0.0), round = 0.5 * (body.x + body.y);
                const float wide = round * (1.2 + 1.2 * (1.0 - exp(-1.5 * age)) * smoothstep(1.0, 5.0, falls));
                const float left = ends * smoothstep(1.0, 4.0, falls) * exp(-age / lasts) * smoothstep(1.35, 0.35, length(x - lerp(newer.xy, older.xy, 0.5)) / wide);
                if (left > most.x) most = float2(left, exp(-3.0 * age / lasts));
            }
            newer = older;
            first = false;
        }
        return most * smoothstep(1.0, 0.85, max(in.x, in.y));
    }
};
