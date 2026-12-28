// What lies on the Earth under a map's outlines: a picture that covers it, or numbers on a grid in colours. The outlines go
// through the map's formula (maps/projection.py); this is that formula backwards, from a point of the map to its place, in the
// same order of its parts. The Earth's size may be anything from a ball in the frame to a street, and its bend from a globe's
// to none, so lengths are measured from the place that is looked at and nothing large is taken from something large.
// `charts` holds the flat maps themselves, written by maps/charts.py from the same formulas that the outlines go through.
import palladion.shader;
import numbers;
import charts;

static const float kPi = 3.14159265358979;

// The view, from its trackers (maps/ground.py `view_of`).
struct EarthView {
    float2 middle;         // of the map, in its own coordinates
    float2 looked;         // the place looked at: longitude, the Earth's turn taken from it, and latitude
    float size, bend, cut; // of a radian there; k, 1 for a globe; the sheet's middle meridian
    float tilt, roll, eye, high; // the eye before the picture, and half the frame's height
    float4 shares, more;   // of the flat maps in the sheet, the rest a globe's
    float4 about;          // of a map about a point: that point, how far from it the place looked at is drawn, and which way, east of north
    float left;            // the globe's
    bool sheet, point;     // whether it is one that a cut lays flat, or one about a point; else a globe

    __init(float4 where, float4 scale, float4 leans, float4 about, float4 shares, float4 more, float2 lens) {
        middle = where.xy;
        looked = where.zw;
        size = scale.x;
        bend = scale.y;
        cut = scale.z;
        tilt = scale.w;
        point = leans.z > 0.0;
        roll = point ? leans.x - leans.y : leans.x;
        eye = lens.x;
        high = lens.y;
        this.about = about;
        this.shares = shares;
        this.more = more;
        const float laid = charts_all(shares, more);
        left = max(1.0 - laid, 0.0);
        sheet = laid > 0.0 && !point;
    }
};

float held(float v, float lo, float hi) { return min(max(v, lo), hi); }

float2 chart(EarthView v, float2 q) { return v.left * float2(q.x * cos(q.y), q.y) + charts_at(v.shares, v.more, q); }

// How far from its middle a map about a point draws what is `c` radians away.
float away(EarthView v, float c) { return v.left * c + charts_away(v.shares, v.more, c); }

// The place that lies there on a map about a point: `E`, `N` and `Z` are its way from the place looked at, eastwards and northwards by the middle's own
// directions carried there, and up. All but `H` are as small as the bend is.
float2 place_about(EarthView v, float k, float E, float N, float Z) {
    const float a = k * v.about.z, sw = sin(v.about.w), cw = cos(v.about.w), sa = sin(a), ca = cos(a);
    const float A = E * sw + N * cw, B = E * cw - N * sw;
    const float H = Z * ca - A * sa, S = Z * sa + A * ca;
    const float want = atan2(sqrt(S * S + B * B), H) / k, w = v.about.w + atan2(B, S), end = charts_reach(v.shares, v.more);
    float c = clamp(want, 0.0, end);
    for (int i = 0; i < 8; ++i) {
        const float s = min(2e-3, 0.1 * end) * (c > 0.5 * end ? -1.0 : 1.0), here = away(v, c);
        c = clamp(c + clamp((want - here) * s / (abs(away(v, c + s) - here) > 1e-9 ? away(v, c + s) - here : s), -0.6, 0.6), 0.0, end);
    }
    const float so = sin(v.about.y), co = cos(v.about.y), sc = sin(c), cc = cos(c);
    const float east = sin(w) * sc, on = cc * co - so * sc * cos(w), up = so * cc + co * sc * cos(w);
    return float2(v.about.x + atan2(east, on), atan2(up, sqrt(east * east + on * on)));
}

// The place under a point of the picture, by up to `rounds` steps from `from`; beyond the horizon the horizon's.
float2 place(EarthView v, float2 at, float2 from, int rounds) {
    const float k = max(v.bend, 5e-5), curve = k / v.size, eye = v.eye;
    const float st = sin(v.tilt), ct = cos(v.tilt), sr = sin(v.roll), cr = cos(v.roll);
    const float q = held((3.0 * v.high * curve - 1.0) * 0.5, 0.0, 1.0);
    // Where the ray from the eye meets the ball: `u` beyond the picture's plane.
    const float2 p = at - v.middle;
    const float aside = p.y * (1.0 - q) * st, rho = dot(p, p);
    const float A = 0.5 * curve * (rho + eye * eye), B = curve * rho + aside - eye * ((1.0 - q) * ct + q);
    const float C = 0.5 * curve * rho + aside - q * (1.0 - q) * (1.0 - ct) / curve;
    const float u = 2.0 * C / max(sqrt(max(B * B - 4.0 * A * C, 0.0)) - B, 1e-6);
    const float3 on = float3((1.0 + u) * p, -eye * u);
    // Its direction from the ball's middle: eastwards, northwards and up from where the view looks.
    const float ahead = ct * on.y - st * on.z, back = -st * q;
    const float E = curve * (cr * on.x - sr * ahead) - sr * back, N = curve * (sr * on.x + cr * ahead) + cr * back;
    const float Z = curve * (st * on.y + ct * on.z) + (1.0 - q) + q * ct;
    if (v.point) return place_about(v, k, E, N, Z);
    const float2 looked = float2(v.looked.x - v.cut, v.looked.y), first = float2(looked.x - 2.0 * kPi * floor(looked.x / (2.0 * kPi) + 0.5), looked.y);
    const float2 sheet0 = v.sheet ? chart(v, first) : float2(0.0);
    const float beta = v.sheet ? k * sheet0.y : v.looked.y, sb = sin(beta), cb = cos(beta);
    const float H = Z * cb - N * sb, S = Z * sb + N * cb, L = sqrt(H * H + E * E);
    const float aside_by = atan2(E, H);
    const float rise = atan2(H > -0.5 * L ? N - sb * E * E / max(L + H, 1e-6) : S * cb - L * sb, L * cb + S * sb);
    if (!v.sheet) return float2(v.looked.x + aside_by, v.looked.y + rise);
    const float c = cos(beta + rise);
    const float2 want = float2(sheet0.x * c / max(cb, 1e-6) + aside_by * c / k, sheet0.y + rise / k);
    // The place that lies there on the sheet.
    const float2 ends = charts_ends(v.shares, v.more);
    const float e = 2e-3;
    float2 g = rounds < 8 ? from : charts_start(v.shares, v.more, want);
    float2 best = g;
    float most = 0.5, missed = 1e30;
    const int steps = clamp(rounds, 1, 8);
    for (int i = 0; i <= steps; ++i) {
        const float s = g.y > 0.0 ? -e : e;
        const float2 here = chart(v, g), off = want - here;
        if (dot(off, off) < missed) {
            missed = dot(off, off);
            best = g;
        }
        if (i == steps || missed < 1e-13) break;
        const float2 ex = (chart(v, g + float2(e, 0.0)) - here) / e, ey = (chart(v, g + float2(0.0, s)) - here) / s;
        const float d = ex.x * ey.y - ey.x * ex.y, by = 1.0 / (abs(d) > 1e-4 ? d : 1e-4);
        if (i > 3) most *= 0.6;
        g.x = held(g.x + held((off.x * ey.y - off.y * ey.x) * by, -1.0, 1.0), -kPi, kPi);
        g.y = held(g.y + held((off.y * ex.x - off.x * ex.y) * by, -most, most), ends.x, ends.y);
    }
    return best;
}

// A place and what a pixel covers there: the longer way across it and the shorter one, in radians of longitude and latitude.
struct Footprint {
    float2 at, x, y;
    __init(EarthView v, PaintPoint p) {
        at = place(v, p.position, float2(0.0), 8);
        x = place(v, p.position + p.positionX, at, 2) - at;
        y = place(v, p.position + p.positionY, at, 2) - at;
        x.x -= 2.0 * kPi * round(x.x / (2.0 * kPi));
        y.x -= 2.0 * kPi * round(y.x / (2.0 * kPi));
        at.x += v.sheet ? v.cut : 0.0;
    }
};

// How a pixel's footprint is gone through: looks along its longer side, `along`, each as wide as the shorter, `least`.
struct Looks {
    float2 along;
    float least;
    int n;
    // `x`, `y`: the footprint's sides in texels.
    __init(float2 x, float2 y) {
        const bool wide = dot(x, x) > dot(y, y);
        along = wide ? x : y;
        const float most = max(length(along), 1e-6), area = abs(x.x * y.y - x.y * y.x);
        least = max(area / most, most / 16.0);
        n = clamp(int(ceil(most / max(least, 1.0))), 1, 16);
    }
    float2 at(int i) { return along * ((float(i) + 0.5) / float(n) - 0.5); }
};

// From the west and the north of `box` (west, south, east, north in radians), as shares of it.
float2 in_box(float4 box, float2 at) {
    const float2 size = max(box.zw - box.xy, float2(1e-6));
    const float east = at.x - box.x;
    return float2((east - 2.0 * kPi * floor(east / (2.0 * kPi))) / size.x, (box.w - at.y) / size.y);
}
float2 step_in_box(float4 box, float2 by) { return by / max(box.zw - box.xy, float2(1e-6)) * float2(1.0, -1.0); }

// Between texels: neither a straight way, whose bends show as a grid, nor so smooth that each texel is a flat patch.
float2 eased(float2 f) { return 0.5 * f * (1.0 + f * (3.0 - 2.0 * f)); }

// A picture that covers the Earth from 180 degrees west, or a part of it, `box`.
struct EarthPicture : IPaint {
    struct Params {
        float4 place, scale, leans, about, shares, more;  // EarthView's
        float2 lens;
        [Color] Tex2D picture;
        Sampler s;
        float2 texels;
        float4 box;
    };
    static const uint reads = kAskedOnce;  // it looks at all that a pixel covers itself

    static float4 look(Params p, float2 uv, float level) {
        if (level > 0.0) return p.picture.SampleLevel(p.s, uv, level);
        const float2 t = uv * p.texels - 0.5;
        return p.picture.SampleLevel(p.s, (floor(t) + 0.5 + eased(frac(t))) / p.texels, 0.0);
    }

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const Footprint f = Footprint(EarthView(p.place, p.scale, p.leans, p.about, p.shares, p.more, p.lens), at);
        const float2 uv = in_box(p.box, f.at);
        const Looks l = Looks(step_in_box(p.box, f.x) * p.texels, step_in_box(p.box, f.y) * p.texels);
        const float level = log2(max(l.least, 1e-6));
        float4 sum = 0.0;
        for (int i = 0; i < clamp(l.n, 1, 16); ++i) sum += look(p, uv + l.at(i) / p.texels, level);
        sum /= float(l.n);
        const float alpha = all(uv >= 0.0) && all(uv <= 1.0) ? sum.a : 0.0;
        return float4(sum.rgb * alpha, alpha);
    }
};

// The light and the shade of mountains over whatever colours lie below. The picture's red, green and blue are its western, middle
// and eastern third, each with `pad` texels of its neighbours at both sides, so that grey takes a third of the room.
struct EarthRelief : IPaint {
    struct Params {
        float4 place, scale, leans, about, shares, more;
        float2 lens;
        Tex2D picture;
        Sampler s;
        float2 texels;    // of the whole, not of the thirds
        float4 box;
        float pad;
        float level;      // the grey of flat land and the sea, where nothing is added
        [Color] float3 shade, light;
        float2 strength;  // of the two
    };
    static const uint reads = kAskedOnce;  // it looks at all that a pixel covers itself

    static float look(Params p, float2 t, float level) {  // `t` in texels of the whole
        const int third = clamp(int(floor(3.0 * t.x / p.texels.x)), 0, 2);
        const float wide = p.texels.x / 3.0;
        float2 q = float2(t.x - float(third) * wide + p.pad, t.y) - 0.5;
        if (level <= 0.0) q = floor(q) + eased(frac(q));
        const float3 v = p.picture.SampleLevel(p.s, (q + 0.5) / float2(wide + 2.0 * p.pad, p.texels.y), clamp(level, 0.0, 4.0)).rgb;
        return third == 0 ? v.r : third == 1 ? v.g : v.b;
    }

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const Footprint f = Footprint(EarthView(p.place, p.scale, p.leans, p.about, p.shares, p.more, p.lens), at);
        const float2 uv = in_box(p.box, f.at);
        const Looks l = Looks(step_in_box(p.box, f.x) * p.texels, step_in_box(p.box, f.y) * p.texels);
        const float level = log2(max(l.least, 1e-6));
        const bool round_ = p.box.z - p.box.x > 6.283;
        float sum = 0.0;
        for (int i = 0; i < clamp(l.n, 1, 16); ++i) {
            float2 t = uv * p.texels + l.at(i);
            if (round_) t.x -= p.texels.x * floor(t.x / p.texels.x);
            sum += look(p, t, level);
        }
        const float raw = sum / float(l.n) - p.level, v = sign(raw) * max(abs(raw) - 0.01, 0.0);  // what is all but flat is flat
        const bool there = all(uv >= 0.0) && all(uv <= 1.0);
        // Nearer than the picture knows the ground a texel is a hill of its own, many pixels wide: there it goes out, by its size in the frame.
        const float known = 1.0 - smoothstep(0.08, 0.2, (p.box.z - p.box.x) / p.texels.x * p.scale.x);
        const float a = there ? known * saturate(v < 0.0 ? -v / p.level * p.strength.x : v / (1.0 - p.level) * p.strength.y) : 0.0;
        return float4((v < 0.0 ? p.shade : p.light) * a, a);
    }
};

// Numbers on a grid of meridians and parallels, in degrees, in the colours of a palette (numbers.slang).
struct EarthNumbers : IPaint {
    struct Params {
        float4 place, scale, leans, about, shares, more;
        float2 lens;
        Field2<float> numbers, shown, numbers4, shown4, numbers16, shown16;  // by longitude and latitude, and coarser copies (coarser.py)
        [Color] Tex2D palette;
        Sampler s;
        float2 span;
        float steps, lines;
        [Color] float4 ink;
        float ink_opacity, width, holes;
        [Color] float4 missing;
        float nearest, grain;
        float2 x, y;  // the part of it that is shown, in degrees
    };
    static const uint reads = kAskedOnce;  // it looks at all that a pixel covers itself

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const NumberColours c = { p.palette, p.s, p.span, p.steps, p.lines, p.ink, p.ink_opacity, p.width, p.holes, p.missing, p.nearest, p.grain };
        const Footprint f = Footprint(EarthView(p.place, p.scale, p.leans, p.about, p.shares, p.more, p.lens), at);
        const float deg = 180.0 / kPi;
        const float2 cell = p.numbers.step;
        const int2 count = p.numbers.count;
        float2 from = f.at * deg - p.numbers.first;
        // Counted from half a cell before the first column, the way that the columns go.
        const float turn = cell.x > 0.0 ? 360.0 : -360.0;
        from.x -= turn * floor(from.x / turn + 0.5 * cell.x / turn);
        const float2 q = from / cell;
        const bool round_ = float(count.x) * abs(cell.x) > 359.9;
        const Numbers2 n = { p.numbers, p.shown, round_ ? int(round(360.0 / abs(cell.x))) : 0, bool2(true), false };
        // It goes half a cell beyond its outer samples.
        const bool off = q.y < -0.51 || q.y > float(count.y) - 0.49 || (!round_ && (q.x < -0.51 || q.x > float(count.x) - 0.49));
        // The part of it that is asked for; an end that is the field's own is no end.
        const float2 ends = p.numbers.first + cell * float2(count - 1), low = min(p.numbers.first, ends), high = max(p.numbers.first, ends), near = 0.01 * abs(cell);
        const float2 place = f.at * deg, pixel = max(max(abs(f.x), abs(f.y)) * deg, float2(1e-7));
        float there = off ? 0.0 : 1.0;
        if (p.y.x > low.y + near.y) there *= saturate((place.y - p.y.x) / pixel.y + 0.5);
        if (p.y.y < high.y - near.y) there *= saturate((p.y.y - place.y) / pixel.y + 0.5);
        if (p.x.x > low.x + near.x || p.x.y < high.x - near.x) {
            const float half_ = 0.5 * (p.x.y - p.x.x), aside = place.x - 0.5 * (p.x.x + p.x.y);
            there *= saturate((half_ - abs(aside - 360.0 * round(aside / 360.0))) / pixel.x + 0.5);
        }
        return c.at(n, n.coarser(p.numbers4, p.shown4), n.coarser(p.numbers16, p.shown16), q, f.x * deg / cell, f.y * deg / cell, there, length(at.positionX));
    }
};
