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

// A picture that covers the Earth from 180 degrees west, or a part of it, `box`: west, south, east, north in radians.
struct EarthPicture : IPaint {
    struct Params {
        float4 place, scale, leans, shares;  // EarthView's
        float2 lens;
        [Color] Tex2D picture;
        Sampler s;
        float2 texels;
        float4 box;
        float strength;
    };
    static const uint reads = 0;

    // One look at it, smooth where a texel is larger than a pixel.
    static float4 look(Params p, float2 uv, float level) {
        if (level > 0.0) return p.picture.SampleLevel(p.s, uv, level);
        const float2 t = uv * p.texels - 0.5, f = frac(t), i = floor(t) + 0.5;
        const float2 a = f * f * (3.0 - 2.0 * f) * 0.5 + f * 0.5;  // between a straight way and a smooth one
        return p.picture.SampleLevel(p.s, (i + a) / p.texels, 0.0);
    }

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const Footprint f = Footprint(EarthView(p.place, p.scale, p.leans, p.shares, p.lens), at);
        const float2 size = max(p.box.zw - p.box.xy, float2(1e-6));
        float2 from = f.at - p.box.xy;
        from.x -= 2.0 * kPi * floor(from.x / (2.0 * kPi));
        const float2 to_uv = float2(1.0, -1.0) / size, uv = float2(0.0, 1.0) + from * to_uv;
        // The mean over the pixel's footprint: looks along its longer side, each as wide as the shorter.
        const float2 x = f.x * to_uv * p.texels, y = f.y * to_uv * p.texels;
        const bool wide = dot(x, x) > dot(y, y);
        const float2 along = wide ? x : y;
        const float most = max(length(along), 1e-6), area = abs(x.x * y.y - x.y * y.x), least = max(area / most, most / 16.0);
        const int n = clamp(int(ceil(most / max(least, 1.0))), 1, 16);
        const float level = log2(max(least, 1e-6));
        float4 sum = 0.0;
        for (int i = 0; i < clamp(n, 1, 16); ++i) sum += look(p, uv + along / p.texels * ((float(i) + 0.5) / float(n) - 0.5), level);
        sum /= float(n);
        const bool there = all(uv >= 0.0) && all(uv <= 1.0);
        const float alpha = there ? sum.a : 0.0;
        // `strength` below 1 brings it nearer to white, for one that multiplies what lies below.
        return float4(lerp(float3(1.0), sum.rgb, p.strength) * alpha, alpha);
    }
};
