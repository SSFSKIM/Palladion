// Numbers on a grid in colours: smooth, in steps, with lines of equal value, with places that have none. What a FieldPaint
// (field_paint.slang) and a map's ground (earth.slang) share; each says where a pixel's middle and its two sides lie on the grid.
import palladion.shader;

static const int kLooks = 32;     // at most in a pixel, where it covers several samples
static const int kClasses = 8;    // each way, of a class

// A column on one axis or two, and beside it how much of each sample is there.
interface INumbers {
    float2 sample(int2 at, bool holes);  // the number and how much of it is there
    bool inside(int2 at);                // whether the grid has it, or has it again
    bool one();                          // of a single axis
    float2 size();                       // so many samples along each
    bool summed();                       // each number is by how much of it is there already, as in a coarser copy
}
struct Numbers2 : INumbers {
    Field2<float> numbers, shown;
    int around;    // after so many columns the first comes again, whatever the field says of its ends: 0 leaves it to the field
    bool2 end;     // the axes that just end
    bool less;
    float2 sample(int2 at, bool holes) {
        const int2 i = around > 0 ? int2(at.x - around * int(floor(float(at.x) / float(around))), at.y) : at;
        return float2(numbers.sample(i), holes ? shown.sample(i) : 1.0);
    }
    bool inside(int2 at) { return (!end.x || around > 0 || (at.x >= 0 && at.x < numbers.count.x)) && (!end.y || (at.y >= 0 && at.y < numbers.count.y)); }
    bool one() { return false; }
    float2 size() { return float2(numbers.count); }
    bool summed() { return less; }
    // The same place's numbers in a coarser copy.
    This coarser(Field2<float> of, Field2<float> there) {
        return { of, there, around > 0 ? int(round(float(around) * float(of.count.x) / float(numbers.count.x))) : 0, end, any(of.count != numbers.count) };
    }
}
struct Numbers1 : INumbers {
    Field1<float> numbers, shown;
    bool end, less;
    float2 sample(int2 at, bool holes) { return float2(numbers.sample(at.x), holes ? shown.sample(at.x) : 1.0); }
    bool inside(int2 at) { return !end || (at.x >= 0 && at.x < numbers.count); }
    bool one() { return true; }
    float2 size() { return float2(float(numbers.count), 1.0); }
    bool summed() { return less; }
    This coarser(Field1<float> of, Field1<float> there) { return { of, there, end, of.count != numbers.count }; }
}

struct NumberColours {
    Tex2D palette;       // 1024 colours in a row, straight
    Sampler s;
    float2 span;         // what its first and its last colour stand for
    float steps;         // so many colours, or smooth: 0
    float lines;         // from one line to the next, or none: 0
    float4 ink;
    float opacity;       // of the lines
    float width;         // of the lines, in the shape's units
    float holes;         // 1 if there are places without a number
    float4 missing;      // the colour there
    float nearest;       // 1: a class, the nearest sample's
    float grain;         // the step in which the greatest of the numbers is kept (field_paint.py): none where they are all whole

    float4 colour(float t) {
        const float4 c = palette.SampleLevel(s, float2((saturate(t) * 1023.0 + 0.5) / 1024.0, 0.5), 0.0);
        return float4(c.rgb * c.a, c.a);
    }

    // Beside what lies where there is no number.
    float4 beside(float4 c, float there) { return c * there + float4(missing.rgb * missing.a, missing.a) * (1.0 - there); }

    // How the numbers go through the middle one of three samples: as through a parabola, but no steeper than the flatter side
    // bears. So beside flat land nothing swings below it, where a line would be drawn round nothing.
    static float slope(float a, float b, float c) {
        const float d = b - a, e = c - b, m = 0.5 * (d + e), most = 3.0 * min(abs(d), abs(e));
        return d * e < 0.0 ? m : clamp(m, -most, most);
    }
    // Between the two middle ones of four at t: the number, and how it changes.
    static float2 between(float4 v, float t) {
        const float m = slope(v.x, v.y, v.z), n = slope(v.y, v.z, v.w), t2 = t * t, t3 = t2 * t;
        return float2(v.y + (v.z - v.y) * (3.0 * t2 - 2.0 * t3) + m * (t3 - 2.0 * t2 + t) + n * (t3 - t2),
                      (v.z - v.y) * (6.0 * t - 6.0 * t2) + m * (3.0 * t2 - 4.0 * t + 1.0) + n * (3.0 * t2 - 2.0 * t));
    }
    // Four in a row, of which `is` says those that are there: the others go on straight from them.
    static float4 full(float4 v, bool4 is) {
        if (!is.y && !is.z) v.y = v.z = is.x ? v.x : v.w;
        else if (!is.y) v.y = is.w ? 2.0 * v.z - v.w : v.z;
        else if (!is.z) v.z = is.x ? 2.0 * v.y - v.x : v.y;
        if (!is.x) v.x = 2.0 * v.y - v.z;
        if (!is.w) v.w = 2.0 * v.z - v.y;
        return v;
    }

    // The number at a place and how it changes over one cell, by the cubics through the samples round it, and beside each how
    // much of it is there.
    static void cubic<N : INumbers>(N n, float2 q, bool holes, inout float2 v, inout float2 dx, inout float2 dy) {
        const float2 low = floor(q), t = q - low;
        const int2 at = int2(low);
        const bool one = n.one();
        float4 r = 0.0, rx = 0.0, s = 1.0, sx = 0.0;
        bool4 is = bool4(false);
        for (int j = 0; j < 4; ++j) {
            if (one && j != 1) continue;
            float4 row = 0.0, there = 1.0;
            bool4 has = bool4(true);
            for (int i = 0; i < 4; ++i) {
                const int2 k = int2(at.x + i - 1, one ? 0 : at.y + j - 1);
                const float2 got = n.sample(k, holes);
                row[i] = got.x;
                there[i] = got.y;
                has[i] = got.y > 0.5 && n.inside(k);
            }
            const float2 a = between(full(row, has), t.x), b = between(there, t.x);
            r[j] = a.x;
            rx[j] = a.y;
            s[j] = b.x;
            sx[j] = b.y;
            is[j] = any(has);
        }
        v = float2(r.y, s.y);
        dx = float2(rx.y, sx.y);
        dy = 0.0;
        if (one) return;
        const float2 a = between(full(r, is), t.y), b = between(s, t.y);
        v = float2(a.x, b.x);
        dy = float2(a.y, b.y);
        dx = float2(between(full(rx, is), t.y).x, between(sx, t.y).x);
    }

    // Between four samples: the number by how much of it is there, and that; one that isn't there counts for nothing, whatever stands in its place.
    static float2 weighed<N : INumbers>(N n, int2 at, bool holes) {
        const float2 v = n.sample(at, holes);
        return n.summed() ? v : float2(v.y > 0.0 ? v.x * v.y : 0.0, v.y);
    }
    static float2 mixed<N : INumbers>(N n, float2 at, bool holes) {
        const float2 low = floor(at), t = at - low;
        const int2 i = int2(low);
        const float2 a = lerp(weighed(n, i, holes), weighed(n, i + int2(1, 0), holes), t.x);
        return n.one() ? a : lerp(a, lerp(weighed(n, i + int2(0, 1), holes), weighed(n, i + int2(1, 1), holes), t.x), t.y);
    }

    // So many looks along a side of a pixel that is `long` cells: one a cell, and two for how the numbers change.
    static float looks(float long_) { return max(ceil(long_), 2.0); }

    // `n`: the grid, and copies of it with fewer samples, each the mean of several (coarser.py), the finest first. `q`: where a
    // pixel's middle lies, in cells from the first sample; `x`, `y`: from there to the next pixels; `there`: how much of the
    // pixel is on the grid at all; `pixel`: how wide it is in the shape's units. Premultiplied.
    float4 at<N : INumbers>(N n, N less, N least, float2 q, float2 x, float2 y, float there, float pixel) {
        const bool gaps = holes > 0.0, one = n.one();
        {  // Turned so that the sides of what it covers are its longest and its shortest way across, square to each other.
            const float turn = 0.5 * atan2(2.0 * dot(x, y), dot(x, x) - dot(y, y) + 1e-30), c = cos(turn), s = sin(turn);
            const float2 a = c * x + s * y;
            y = c * y - s * x;
            x = a;
        }
        const float far = length(x), aside = one ? 0.0 : length(y);
        if (nearest > 0.0) {  // each sample its own colour, their edges mixed as the pixel covers them
            const int kx = clamp(int(ceil(far)), 4, kClasses), ky = one ? 1 : clamp(int(ceil(length(y))), 4, kClasses);
            float4 sum = 0.0;
            for (int j = 0; j < clamp(ky, 1, kClasses); ++j)
                for (int i = 0; i < clamp(kx, 1, kClasses); ++i) {
                    const float2 o = (float2(i, j) + 0.5) / float2(kx, ky) - 0.5;
                    const float2 v = n.sample(int2(floor(q + x * o.x + y * o.y + 0.5)), gaps);
                    sum += beside(colour((v.x - span.x) / (span.y - span.x)), saturate(v.y));
                }
            return sum / float(kx * ky) * there;
        }
        float2 v, dx, dy;  // how it changes to the next pixel
        if (far < 1.0) {
            float2 a, b;
            cubic(n, q, gaps, v, a, b);
            dx = a * x.x + b * x.y;
            dy = a * y.x + b * y.y;
        } else {
            // The finest of the grids in which as many looks as it covers cells are not too many, that none is passed over.
            N of = n;
            float2 by = 1.0;
            for (int k = 0; k < 2; ++k) {
                if (looks(length(x * by)) * (one ? 1.0 : looks(length(y * by))) <= float(kLooks)) break;
                if (k == 0) of = less;
                else of = least;
                by = of.size() / n.size();
            }
            q = (q + 0.5) * by - 0.5;
            x *= by;
            y *= by;
            const int ny = one ? 1 : clamp(int(looks(length(y))), 2, 5), nx = clamp(int(looks(length(x))), 2, kLooks / ny);
            v = dx = dy = 0.0;
            for (int i = 0; i < clamp(nx * ny, 1, kLooks); ++i) {
                const float2 o = (float2(i / ny, i - i / ny * ny) + 0.5) / float2(nx, ny) - 0.5, s = mixed(of, q + x * o.x + y * o.y, gaps);
                v += s;
                dx += s * o.x;
                dy += s * o.y;
            }
            const float m = float(nx * ny);
            v /= m;
            dx *= 12.0 / (m * (1.0 - 1.0 / float(nx * nx)));  // over the looks' own spread
            dy *= one ? 0.0 : 12.0 / (m * (1.0 - 1.0 / float(ny * ny)));
            if (gaps) {  // the mean of those that are there
                const float w = max(v.y, 0.05);
                dx.x = (dx.x - v.x / w * dx.y) / w;
                dy.x = (dy.x - v.x / w * dy.y) / w;
                v.x /= w;
            }
        }
        const float there_ = gaps ? saturate((v.y - 0.5) / max(length(float2(dx.y, dy.y)), 1e-4) + 0.5) : 1.0;
        const float change = length(float2(dx.x, dy.x)), wide = span.y - span.x;
        const float slope_ = length(float2(dx.x / max(far, 1e-30), aside > 0.0 ? dy.x / aside : 0.0));  // from one sample to the next, whatever a pixel covers
        float t = (v.x - span.x) / wide;
        if (steps > 0.0) {  // the edge between two steps as wide as a pixel; what lies flat on it is the upper one's
            const float s = t * steps, e = round(s), by = max(change / abs(wide) * steps, 1e-6);
            t = (clamp(e - 0.5 + saturate((s - e + 1e-3) / by + 0.5), 0.5, steps - 0.5) - 0.5) / max(steps - 1.0, 1.0);
        }
        float4 c = colour(t);
        if (lines > 0.0) {
            const float k = v.x / lines - 1e-3, off = lines * abs(k - round(k)) / max(change, 1e-30);  // just above what is flat on a level
            const float half_ = 0.5 * width / max(pixel, 1e-9);
            // Where they lie closer than they are wide they fade into the mean. What is flat has no line: where from one sample to the
            // next the numbers change by less than a 100000th of the way between two lines, or by no more than their rounding does.
            const float a = ink.a * opacity * saturate(half_ + 0.5 - off) * saturate(lines / max(change, 1e-30) / 3.0 - 0.5)
                * smoothstep(max(1e-5 * lines, 4.0 * grain), max(1e-4 * lines, 8.0 * grain), slope_);
            c = c * (1.0 - a) + float4(ink.rgb, 1.0) * a;
        }
        return beside(c, there_) * there;
    }
}
