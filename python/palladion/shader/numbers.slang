// Numbers on a grid in colours: smooth, in steps, with lines of equal value, with places that have none. What a FieldPaint
// (field_paint.slang) and a map's ground (earth.slang) share; each says where a pixel's middle and its two sides lie on the grid.
import palladion.shader;

// A column on one axis or two, and beside it how much of each sample is there.
interface INumbers {
    float2 sample(int2 at, bool holes);  // the number, and how much of it is there
    float2 mixed(float2 at, bool holes); // the same between samples
    int2 count();
}
struct Numbers2 : INumbers {
    Field2<float> numbers, shown;
    int around;  // after so many columns the first comes again, whatever the field says of its ends: 0 leaves it to the field
    float2 sample(int2 at, bool holes) {
        const int2 i = around > 0 ? int2(at.x - around * int(floor(float(at.x) / float(around))), at.y) : at;
        return float2(numbers.sample(i), holes ? shown.sample(i) : 1.0);
    }
    float2 mixed(float2 at, bool holes) {
        if (around > 0) {
            const float2 low = floor(at), t = at - low;
            const int2 i = int2(low);
            return lerp(lerp(sample(i, holes), sample(i + int2(1, 0), holes), t.x), lerp(sample(i + int2(0, 1), holes), sample(i + int2(1, 1), holes), t.x), t.y);
        }
        return float2(numbers.at(at * numbers.step + numbers.first), holes ? shown.at(at * shown.step + shown.first) : 1.0);
    }
    int2 count() { return numbers.count; }
}
struct Numbers1 : INumbers {
    Field1<float> numbers, shown;
    float2 sample(int2 at, bool holes) { return float2(numbers.sample(at.x), holes ? shown.sample(at.x) : 1.0); }
    float2 mixed(float2 at, bool holes) {
        return float2(numbers.at(at.x * numbers.step + numbers.first), holes ? shown.at(at.x * shown.step + shown.first) : 1.0);
    }
    int2 count() { return int2(numbers.count, 1); }
}

struct NumberColours {
    Tex2D palette;       // 1024 colours in a row
    Sampler s;
    float2 span;         // what its first and its last colour stand for
    float steps;         // so many colours, or smooth: 0
    float lines;         // from one line to the next, or none: 0
    float4 ink;
    float width;         // of the lines, in the shape's units
    float holes;         // 1 if there are places without a number
    float4 missing;      // the colour there
    float nearest;       // 1: a class, the nearest sample's

    float3 colour(float t) { return palette.SampleLevel(s, float2((saturate(t) * 1023.0 + 0.5) / 1024.0, 0.5), 0.0).rgb; }

    // Over what lies where there is no number.
    float4 over(float3 c, float there) {
        const float4 m = float4(missing.rgb * missing.a, missing.a);
        return float4(c, 1.0) * there + m * (1.0 - there);
    }

    // The numbers at a place and how they change over one cell, by the cubics through the samples round it.
    static void cubic<N : INumbers>(N n, float2 q, bool holes, inout float2 v, inout float2 dx, inout float2 dy) {
        const float2 low = floor(q), t = q - low, t2 = t * t, t3 = t2 * t;
        const float2 w[4] = { -0.5 * t3 + t2 - 0.5 * t, 1.5 * t3 - 2.5 * t2 + 1.0, -1.5 * t3 + 2.0 * t2 + 0.5 * t, 0.5 * t3 - 0.5 * t2 };
        const float2 d[4] = { -1.5 * t2 + 2.0 * t - 0.5, 4.5 * t2 - 5.0 * t, -4.5 * t2 + 4.0 * t + 0.5, 1.5 * t2 - t };
        v = dx = dy = 0.0;
        const bool one = n.count().y == 1;
        for (int j = one ? 1 : 0; j < (one ? 2 : 4); ++j)
            for (int i = 0; i < 4; ++i) {
                const float2 s = n.sample(int2(low) + int2(i - 1, one ? 0 : j - 1), holes);
                v += s * (w[i].x * (one ? 1.0 : w[j].y));
                dx += s * (d[i].x * (one ? 1.0 : w[j].y));
                dy += s * (one ? 0.0 : w[i].x * d[j].y);
            }
    }

    // `q`: where a pixel's middle lies, in cells from the first sample; `x`, `y`: from there to the next pixels; `there`: how
    // much of the pixel is on the grid at all; `pixel`: how wide it is in the shape's units. Premultiplied.
    float4 at<N : INumbers>(N n, float2 q, float2 x, float2 y, float there, float pixel) {
        const bool gaps = holes > 0.0;
        const float far = max(dot(x, x), dot(y, y));
        if (nearest > 0.0) {  // each sample its own colour, their edges mixed as the pixel covers them
            float4 sum = 0.0;
            const int k = far > 1.0 ? 6 : 4;
            for (int j = 0; j < clamp(k, 1, 6); ++j)
                for (int i = 0; i < clamp(k, 1, 6); ++i) {
                    const float2 o = (float2(i, j) + 0.5) / float(k) - 0.5;
                    const float2 v = n.sample(int2(floor(q + x * o.x + y * o.y + 0.5)), gaps);
                    sum += over(colour((v.x - span.x) / (span.y - span.x)), v.y);
                }
            return sum / float(k * k) * there;
        }
        float2 v, dx, dy;  // how it changes to the next pixel
        if (far < 1.0) {
            float2 a, b;
            cubic(n, q, gaps, v, a, b);
            dx = a * x.x + b * x.y;
            dy = a * y.x + b * y.y;
        } else {
            const int k = clamp(int(ceil(sqrt(far))), 2, 4);
            v = dx = dy = 0.0;
            for (int j = 0; j < clamp(k, 1, 4); ++j)
                for (int i = 0; i < clamp(k, 1, 4); ++i) {
                    const float2 o = (float2(i, j) + 0.5) / float(k) - 0.5, s = n.mixed(q + x * o.x + y * o.y, gaps);
                    v += s;
                    dx += s * o.x;
                    dy += s * o.y;
                }
            const float m = float(k * k);
            v /= m;
            dx *= 12.0 / m;
            dy *= 12.0 / m;
        }
        float full = 1.0;
        if (gaps) {
            full = saturate((v.y - 0.5) / max(length(float2(dx.y, dy.y)), 1e-4) + 0.5);
            const float w = max(v.y, 0.05);
            dx.x = (dx.x - v.x / w * dx.y) / w;
            dy.x = (dy.x - v.x / w * dy.y) / w;
            v.x /= w;
        }
        const float change = max(length(float2(dx.x, dy.x)), 1e-9), wide = span.y - span.x;
        float t = (v.x - span.x) / wide;
        if (steps > 0.0) {  // the edge between two steps as wide as a pixel
            const float s = t * steps, e = round(s), by = max(change / abs(wide) * steps, 1e-6);
            t = (clamp(e - 0.5 + saturate((s - e) / by + 0.5), 0.5, steps - 0.5) - 0.5) / max(steps - 1.0, 1.0);
        }
        float3 c = colour(t);
        if (lines > 0.0) {
            const float off = abs(v.x - lines * round(v.x / lines)) / change, half_ = 0.5 * width / max(pixel, 1e-9);
            // Where they lie closer than they are wide they fade into the mean.
            c = lerp(c, ink.rgb, ink.a * saturate(half_ + 0.5 - off) * saturate(lines / change / 3.0 - 0.5));
        }
        return over(c, full) * there;
    }
}
