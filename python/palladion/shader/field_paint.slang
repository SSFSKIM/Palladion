// `P.FieldPaint`: a field of two axes, or of one, that fills the box of what it paints.
import palladion.shader;
import numbers;

struct FieldColours2 : IPaint {
    struct Params {
        Field2<float> numbers, shown;
        [Color] Tex2D palette;
        Sampler s;
        float2 span;
        float steps, lines;
        [Color] float4 ink;
        float width, holes;
        [Color] float4 missing;
        float nearest;
        float2 x, y;  // the places at the box's left and right, at its foot and top, in the field's own units
    };
    static const uint reads = 0;

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const NumberColours c = { p.palette, p.s, p.span, p.steps, p.lines, p.ink, p.width, p.holes, p.missing, p.nearest };
        const Numbers2 n = { p.numbers, p.shown, 0 };
        const float2 by = float2(p.x.y - p.x.x, p.y.y - p.y.x) / p.numbers.step;
        const float2 q = (float2(p.x.x, p.y.x) - p.numbers.first) / p.numbers.step + at.box * by;
        return c.at(n, q, at.boxX * by, at.boxY * by, 1.0, at.step);
    }
};

struct FieldColours1 : IPaint {
    struct Params {
        Field1<float> numbers, shown;
        [Color] Tex2D palette;
        Sampler s;
        float2 span;
        float steps, lines;
        [Color] float4 ink;
        float width, holes;
        [Color] float4 missing;
        float nearest;
        float2 x, y;  // the places at the box's left and right, at its foot and top, in the field's own units
    };
    static const uint reads = 0;

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const NumberColours c = { p.palette, p.s, p.span, p.steps, p.lines, p.ink, p.width, p.holes, p.missing, p.nearest };
        const Numbers1 n = { p.numbers, p.shown };
        const float by = (p.x.y - p.x.x) / p.numbers.step;
        const float2 q = float2((p.x.x - p.numbers.first) / p.numbers.step + at.box.x * by, 0.0);
        return c.at(n, q, float2(at.boxX.x * by, 0.0), float2(at.boxY.x * by, 0.0), 1.0, at.step);
    }
};
