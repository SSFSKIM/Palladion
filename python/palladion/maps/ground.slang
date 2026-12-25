// What lies on the Earth under a map's outlines: a picture that covers it, or numbers on a grid in colours. The outlines go
// through the map's formula (projection.py); this is that formula backwards, from a point of the map to its place, in the
// same order of its parts. The Earth's size may be anything from a ball in the frame to a street, and its bend from a globe's
// to none, so lengths are measured from the place that is looked at and nothing large is taken from something large.
import palladion.shader;

static const float kPi = 3.14159265358979;

// The view, from its trackers (world_map.py `state`).
struct EarthView {
    float2 middle;         // of the map, in its own coordinates
    float2 looked;         // the place looked at: longitude, the Earth's turn taken from it, and latitude
    float size, bend, cut; // of a radian there; k, 1 for a globe; the sheet's middle meridian
    float tilt, roll, eye, high; // the eye before the picture, and half the frame's height
    float4 shares;         // of the flat maps in the sheet, the rest a globe's: equal earth, natural earth, winkel tripel, mollweide
    float2 more;           // mercator, equirectangular
    float left;            // the globe's
    bool sheet;            // whether it is one, or a globe

    __init(float4 where, float4 scale, float4 leans, float4 shares, float2 lens) {
        middle = where.xy;
        looked = where.zw;
        size = scale.x;
        bend = scale.y;
        cut = scale.z;
        tilt = scale.w;
        roll = leans.x;
        more = leans.yz;
        eye = lens.x;
        high = lens.y;
        this.shares = shares;
        const float laid = dot(shares, float4(1.0)) + leans.y + leans.z;
        left = max(1.0 - laid, 0.0);
        sheet = laid > 0.0;
    }
};

float held(float v, float lo, float hi) { return min(max(v, lo), hi); }

float2 chart(EarthView v, float2 q) {
    const float x = q.x, y = q.y, c = cos(y), s = sin(y);
    float2 at = v.left * float2(x * c, y);
    if (v.shares.x > 0.0) {
        const float t = asin(held(0.8660254037844386 * s, -1.0, 1.0)), t2 = t * t, t6 = t2 * t2 * t2;
        const float slope = 1.340264 + 3.0 * -0.081106 * t2 + t6 * (7.0 * 0.000893 + 9.0 * 0.003796 * t2);
        at += v.shares.x * float2(x * cos(t) / (0.8660254037844386 * slope), t * (1.340264 + -0.081106 * t2 + t6 * (0.000893 + 0.003796 * t2)));
    }
    if (v.shares.y > 0.0) {
        const float q2 = y * y, q4 = q2 * q2;
        at += v.shares.y * float2(x * (0.8707 - 0.131979 * q2 + q4 * (-0.013791 + q4 * (0.003971 * q2 - 0.001529 * q4))),
                                  y * (1.007226 + q2 * (0.015085 + q4 * (-0.044475 + 0.028874 * q2 - 0.005916 * q4))));
    }
    if (v.shares.z > 0.0) {
        const float d = acos(held(c * cos(x * 0.5), -1.0, 1.0)), n = d > 1e-3 ? d / max(sin(d), 1e-6) : 1.0 + d * d / 6.0;
        at += v.shares.z * float2(x * (1.0 / kPi) + c * sin(x * 0.5) * n, (y + s * n) * 0.5);
    }
    if (v.shares.w > 0.0) {
        const float a = abs(y) * (2.0 / kPi);
        float t = y * (0.7854 + a * a * (-0.05 + 0.2646 * a));
        for (int i = 0; i < 3; ++i) t -= (2.0 * t + sin(2.0 * t) - kPi * s) / max(2.0 + 2.0 * cos(2.0 * t), 1e-3);
        at += v.shares.w * float2(x * (2.0 * 1.4142135623731 / kPi) * cos(t), 1.4142135623731 * sin(t));
    }
    if (v.more.x > 0.0) {
        const float m = held(y, -1.4311699866353502, 1.4311699866353502);
        at += v.more.x * float2(x, log(max(tan(kPi * 0.25 + m * 0.5), 1e-6)));
    }
    return at + v.more.y * float2(x, y);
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
    const float top = v.more.x < 0.999 ? kPi * 0.5 : 1.4311699866353502, e = 2e-3;
    float2 g = rounds < 8 ? from : float2(held(want.x, -3.0, 3.0), held(want.y, -1.3, 1.3));
    float most = 0.5;
    for (int i = 0; i < clamp(rounds, 1, 8); ++i) {
        const float s = g.y > 0.0 ? -e : e;
        const float2 here = chart(v, g), off = want - here;
        if (dot(off, off) < 1e-13) break;
        const float2 ex = (chart(v, g + float2(e, 0.0)) - here) / e, ey = (chart(v, g + float2(0.0, s)) - here) / s;
        const float d = ex.x * ey.y - ey.x * ex.y, by = 1.0 / (abs(d) > 1e-4 ? d : 1e-4);
        if (i > 3) most *= 0.4;
        g.x = held(g.x + held((off.x * ey.y - off.y * ey.x) * by, -1.0, 1.0), -kPi, kPi);
        g.y = held(g.y + held((off.y * ex.x - off.x * ex.y) * by, -most, most), -top, top);
    }
    return g;
}

// A place and what a pixel covers there: the longer way across it and the shorter one, in radians of longitude and latitude.
struct Footprint {
    float2 at, x, y;
    __init(EarthView v, PaintPoint p) {
        at = place(v, p.position, float2(0.0), 8);
        x = place(v, p.position + p.positionX, at, 2) - at;
        y = place(v, p.position + p.positionY, at, 2) - at;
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
        float4 place, scale, leans, shares;  // EarthView's
        float2 lens;
        [Color] Tex2D picture;
        Sampler s;
        float2 texels;
        float4 box;
    };
    static const uint reads = 0;

    static float4 look(Params p, float2 uv, float level) {
        if (level > 0.0) return p.picture.SampleLevel(p.s, uv, level);
        const float2 t = uv * p.texels - 0.5;
        return p.picture.SampleLevel(p.s, (floor(t) + 0.5 + eased(frac(t))) / p.texels, 0.0);
    }

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const Footprint f = Footprint(EarthView(p.place, p.scale, p.leans, p.shares, p.lens), at);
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
        float4 place, scale, leans, shares;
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
    static const uint reads = 0;

    static float look(Params p, float2 t, float level) {  // `t` in texels of the whole
        const int third = clamp(int(floor(3.0 * t.x / p.texels.x)), 0, 2);
        const float wide = p.texels.x / 3.0;
        float2 q = float2(t.x - float(third) * wide + p.pad, t.y) - 0.5;
        if (level <= 0.0) q = floor(q) + eased(frac(q));
        const float3 v = p.picture.SampleLevel(p.s, (q + 0.5) / float2(wide + 2.0 * p.pad, p.texels.y), clamp(level, 0.0, 4.0)).rgb;
        return third == 0 ? v.r : third == 1 ? v.g : v.b;
    }

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const Footprint f = Footprint(EarthView(p.place, p.scale, p.leans, p.shares, p.lens), at);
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

// Numbers on a grid of meridians and parallels in the colours of a palette, smooth, in steps, or with lines of equal value.
struct EarthNumbers : IPaint {
    struct Params {
        float4 place, scale, leans, shares;
        float2 lens;
        Field2<float2> numbers;  // the number, and 1 where there is one, by longitude and latitude in degrees
        [Color] Tex2D palette;
        Sampler s;
        float2 span;             // what its first and its last colour stand for
        float steps;             // so many colours, or smooth: 0
        float lines;             // from one line to the next, or none: 0
        [Color] float4 ink;
        float width;             // of the lines, in the scene's units
        float holes;             // 1 if there are places without a number
    };
    static const uint reads = 0;

    // The numbers at a place and how they change over one cell, by the cubics through the samples round it.
    static void cubic(Params p, float2 q, inout float2 v, inout float2 dx, inout float2 dy) {
        const float2 low = floor(q), t = q - low;
        const float2 t2 = t * t, t3 = t2 * t;
        const float2 w[4] = { -0.5 * t3 + t2 - 0.5 * t, 1.5 * t3 - 2.5 * t2 + 1.0, -1.5 * t3 + 2.0 * t2 + 0.5 * t, 0.5 * t3 - 0.5 * t2 };
        const float2 d[4] = { -1.5 * t2 + 2.0 * t - 0.5, 4.5 * t2 - 5.0 * t, -4.5 * t2 + 4.0 * t + 0.5, 1.5 * t2 - t };
        v = dx = dy = 0.0;
        for (int j = 0; j < 4; ++j)
            for (int i = 0; i < 4; ++i) {
                const float2 s = p.numbers.sample(int2(low) + int2(i - 1, j - 1));
                v += s * (w[i].x * w[j].y);
                dx += s * (d[i].x * w[j].y);
                dy += s * (w[i].x * d[j].y);
            }
    }

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const Footprint f = Footprint(EarthView(p.place, p.scale, p.leans, p.shares, p.lens), at);
        const float deg = 180.0 / kPi;
        const float2 cell = p.numbers.step, x = f.x * deg / cell, y = f.y * deg / cell;
        float2 from = f.at * deg - p.numbers.first;
        from.x -= 360.0 * floor(from.x / 360.0 + 0.5 * abs(cell.x) / 360.0);
        const float2 q = from / cell;
        float2 v, dx, dy;  // how it changes to the next pixel
        const float far = max(dot(x, x), dot(y, y));
        if (far < 1.0) {
            float2 a, b;
            cubic(p, q, v, a, b);
            dx = a * x.x + b * x.y;
            dy = a * y.x + b * y.y;
        } else {
            const int n = clamp(int(ceil(sqrt(far))), 2, 4);
            v = dx = dy = 0.0;
            for (int j = 0; j < clamp(n, 1, 4); ++j)
                for (int i = 0; i < clamp(n, 1, 4); ++i) {
                    const float2 o = (float2(i, j) + 0.5) / float(n) - 0.5;
                    const float2 s = p.numbers.at((q + x * o.x + y * o.y) * cell + p.numbers.first);
                    v += s;
                    dx += s * o.x;
                    dy += s * o.y;
                }
            const float m = float(n * n);
            v /= m;
            dx *= 12.0 / m;
            dy *= 12.0 / m;
        }
        float there = 1.0;
        const int2 count = p.numbers.count;
        const bool round_ = float(count.x) * abs(cell.x) > 359.9;
        if (p.holes > 0.0) {
            there = saturate((v.y - 0.5) / max(length(float2(dx.y, dy.y)), 1e-4) + 0.5);
            const float w = max(v.y, 0.05);
            dx.x = (dx.x - v.x / w * dx.y) / w;
            dy.x = (dy.x - v.x / w * dy.y) / w;
            v.x /= w;
        }
        // It goes half a cell beyond its outer samples.
        if (q.y < -0.51 || q.y > float(count.y) - 0.49 || (!round_ && (q.x < -0.51 || q.x > float(count.x) - 0.49))) there = 0.0;
        const float change = max(length(float2(dx.x, dy.x)), 1e-9), wide = p.span.y - p.span.x;
        float t = (v.x - p.span.x) / wide;
        if (p.steps > 0.0) {  // the edge between two steps as wide as a pixel
            const float s = t * p.steps, e = round(s), by = max(change / abs(wide) * p.steps, 1e-6);
            t = (clamp(e - 0.5 + saturate((s - e) / by + 0.5), 0.5, p.steps - 0.5) - 0.5) / max(p.steps - 1.0, 1.0);
        }
        float3 c = p.palette.SampleLevel(p.s, float2((saturate(t) * 1023.0 + 0.5) / 1024.0, 0.5), 0.0).rgb;
        if (p.lines > 0.0) {
            const float off = abs(v.x - p.lines * round(v.x / p.lines)) / change, pixel = length(at.positionX), half_ = 0.5 * p.width / max(pixel, 1e-9);
            // Where they lie closer than they are wide they fade into the mean.
            c = lerp(c, p.ink.rgb, p.ink.a * saturate(half_ + 0.5 - off) * saturate(p.lines / change / 3.0 - 0.5));
        }
        return float4(c * there, there);
    }
};
