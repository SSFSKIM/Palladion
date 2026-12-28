// `P.FieldPaint`: a field of two axes, or of one, that fills the box of what it paints.
import palladion.shader;
import numbers;

struct FieldColours2 : IPaint {
    struct Params {
        Field2<float> numbers, shown, numbers4, shown4, numbers16, shown16;  // and coarser copies (coarser.py)
        [Color] Tex2D palette;
        Sampler s;
        float2 span;
        float steps, lines;
        [Color] float4 ink;
        float ink_opacity, width, holes;
        [Color] float4 missing;
        float nearest, grain;
        float2 end;   // 1 for an axis that just ends, whose numbers don't come again
        float2 x, y;  // the places at the box's left and right, at its foot and top, in the field's own units
    };
    static const uint reads = kAskedOnce;  // it looks at all that a pixel covers itself

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const NumberColours c = { p.palette, p.s, p.span, p.steps, p.lines, p.ink, p.ink_opacity, p.width, p.holes, p.missing, p.nearest, p.grain };
        const Numbers2 n = { p.numbers, p.shown, 0, p.end > 0.0, false };
        const float2 by = float2(p.x.y - p.x.x, p.y.y - p.y.x) / p.numbers.step;
        const float2 q = (float2(p.x.x, p.y.x) - p.numbers.first) / p.numbers.step + at.box * by;
        return c.at(n, n.coarser(p.numbers4, p.shown4), n.coarser(p.numbers16, p.shown16), q, at.boxX * by, at.boxY * by, 1.0, at.step);
    }
};

struct FieldColours1 : IPaint {
    struct Params {
        Field1<float> numbers, shown, numbers4, shown4, numbers16, shown16;
        [Color] Tex2D palette;
        Sampler s;
        float2 span;
        float steps, lines;
        [Color] float4 ink;
        float ink_opacity, width, holes;
        [Color] float4 missing;
        float nearest, grain;
        float2 end;   // 1 for an axis that just ends, whose numbers don't come again
        float2 x, y;  // the places at the box's left and right, at its foot and top, in the field's own units
        float upright;  // 1: its axis is y
    };
    static const uint reads = kAskedOnce;  // it looks at all that a pixel covers itself

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const NumberColours c = { p.palette, p.s, p.span, p.steps, p.lines, p.ink, p.ink_opacity, p.width, p.holes, p.missing, p.nearest, p.grain };
        const Numbers1 n = { p.numbers, p.shown, p.end.x > 0.0, false };
        const bool up = p.upright > 0.0;
        const float2 part = up ? p.y : p.x;
        const float3 along = up ? float3(at.box.y, at.boxX.y, at.boxY.y) : float3(at.box.x, at.boxX.x, at.boxY.x);
        const float by = (part.y - part.x) / p.numbers.step;
        const float2 q = float2((part.x - p.numbers.first) / p.numbers.step + along.x * by, 0.0);
        return c.at(n, n.coarser(p.numbers4, p.shown4), n.coarser(p.numbers16, p.shown16), q, float2(along.y * by, 0.0), float2(along.z * by, 0.0), 1.0, at.step);
    }
};
