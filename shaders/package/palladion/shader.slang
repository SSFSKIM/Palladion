// What an author's shader is written against: `import palladion.shader;`. C12 N6
// (docs/doperpowers/plans/2026-12-11-p1-c12-n6-package-shaders.md); the engine's side is cpp/shaderc.
//
// An author writes a type that implements one of the interfaces below; the engine calls it. For all of them:
//  - `Params` is a struct of numbers, vectors, matrices, arrays of them, Tex2D and Sampler handles, and numbers on a grid
//    (Field1, Field2, Field3), in any order. The
//    scene gives each field its value, by its name; one that moves is animated there, so a shader never sees the time.
//    [Color] marks a colour: an author gives it as any other colour, and it arrives as the point's own colours are. On a
//    Tex2D it says that the picture holds colours, which arrive likewise, and not numbers, which arrive as stored.
//    [Range(low, high)] says what a number may be: the scene's values are held to it, and the shader is tried over it.
//  - A function returns the same for the same arguments. It has no pointer, no global and no binding, and no derivative
//    either (ddx, Sample): what a pixel covers is passed in.
//  - A loop counts to a limit with a greatest value, or the shader is refused: a pixel that never ends stops the GPU for all
//    programs. for (int i = 0; i < 200 && more; ++i), with clamp(p.count, 0, 64) or a [Range] on the field where it is given.
//  - `seed` is a random number's only source. One shader has one seed, in every frame and at every size, whatever its values
//    are, and it is its type's name alone: so a pattern made from it holds still while a colour fades, and while its author edits it. What should flicker takes a value that moves, and two
//    uses that should differ take a number each from the scene: see random().
//  - A pattern finer than a pixel has to fade to its mean, or it shimmers when it moves:
//        lerp(mean, pattern, resolved(period, max(length(at.positionX), length(at.positionY))))
//  - Colours are linear light in the sRGB primaries, but for a paint's, which are sRGB-encoded.
//  - A build says what it would advise of a shader. A file that has a line `// advice: off` is as its author wants it.
module shader;
#include "palladion/light_colour.slang"

[__AttributeUsage(_AttributeTargets.Var)]
public struct ColorAttribute {}
[__AttributeUsage(_AttributeTargets.Var)]
public struct RangeAttribute {
    public float low;
    public float high;
}

public typealias Tex2D = DescriptorHandle<Texture2D<float4>>;
public typealias Tex2DUint = DescriptorHandle<Texture2D<uint>>;
public typealias Sampler = DescriptorHandle<SamplerState>;

// 1 where a pattern that repeats every `period` can be drawn by pixels `step` apart, 0 where it is as fine as they are.
public float resolved(float period, float step) { return saturate(0.5 * period / max(step, 1e-30) - 1.0); }

// Steps and what repeats, as a pixel sees them that covers `width` of `x`: the exact mean over it, so that an edge is a pixel wide, and what is
// finer than pixels its mean. By x = length(at.place.xy) / year, a log's rings, `width` is at.width / year.
//   past(edge, x, width): how much of it lies past the edge, step(edge, x).
//   striped(x, share, width): the first `share` of each unit, frac(x) < share: stripes, contour lines, joints between tiles.
//   rising(x, width): frac(x), which rises through each unit and falls back at once: what a ring's or a wave's own shape is made of,
//       as smoothstep(0.3, 1.0, rising(x, width)).
public float past(float edge, float x, float width) { return width > 0.0 ? saturate((x - edge) / width + 0.5) : step(edge, x); }
public float striped(float x, float share, float width) {
    if (width <= 0.0) return frac(x) < share ? 1.0 : 0.0;
    const float wide = max(width, 1e-5), from = x - 0.5 * wide, a = from - floor(from), b = a + wide, held = saturate(share);
    return saturate((floor(b) * held + min(b - floor(b), held) - min(a, held)) / wide);
}
public float rising(float x, float width) {
    if (width <= 0.0) return frac(x);
    const float wide = max(width, 1e-5), from = x - 0.5 * wide, a = from - floor(from), b = a + wide, n = floor(b), left = b - n;
    return n == 0.0 ? a + 0.5 * wide : saturate(0.5 * (n + left * left - a * a) / wide);
}

// A random number in [0, 1) for each cell of a grid, the same bits on every machine. `number` tells apart what draws from
// one seed: let it be a value of Params, or two shapes with one paint have the same grain. A grain that looks alike at
// every size has cells of the frame's units: int3(int2(floor(at.position / size)), 0).
public float random(uint seed, uint number, int3 cell) { return random3(seed, number, cell).x; }
public float3 random3(uint seed, uint number, int3 cell) {  // three of them at once
    uint3 v = uint3(cell) ^ uint3(seed, number * 0x9e3779b9u, seed * 0x85ebca6bu + number);
    // PCG's three-dimensional hash (Jarzynski and Olano, "Hash Functions for GPU Rendering", 2020).
    v = v * 1664525u + 1013904223u;
    v += v.yzx * v.zxy;
    v ^= v >> 16u;
    v += v.yzx * v.zxy;
    return float3(v >> 8) * 0x1p-24;
}

// Clouds, smoke, marble, worn paint: a field that goes smoothly up and down about once a unit, 0 to 1 and 0.5 in the mean, with
// no direction or grid to be seen (Perlin's, 1985). Of several `octaves`, up to 8, each is twice as fine as the one before it and half
// as strong; those finer than `width`, how wide a pixel or a step is there, fade out and are not worked out: they cost no time. What
// scales the place scales the width: noise(seed, 3.0 * at.place, 3.0 * at.width, 5). On a surface at.noise(3.0, 5) does so by itself.
public float noise(uint seed, float3 at, float width = 0.0, int octaves = 1) { return saturate(0.5 + rises(seed, at, width, octaves).value); }

// The same before it is held to 0 to 1, how it changes with the place, and what of its change is too fine to be seen: the mean square
// along any one axis.
struct Rise {
    float value;
    float3 slope;
    float lost;
};
static const float kRise = 0.85, kSteep = 0.248;  // of one octave of strength 1, the mean square of its change along an axis
Rise rises(uint seed, float3 at, float width, int octaves) {
    Rise o = { 0.0, float3(0.0), 0.0 };
    const uint start = seed * 0x85ebca6bu + 0x6a09e667u;
    float share = kRise, often = 1.0;
    for (int k = 0; k < 8 && k < octaves; ++k) {
        const float seen = resolved(1.0, width);
        if (seen <= 0.0) {  // nor any after it: their changes are all as steep
            o.lost += float(min(octaves, 8) - k) * (kRise * kRise * kSteep);
            break;
        }
        const float3 cell = floor(at), t = at - cell, w = t * t * t * (t * (t * 6.0 - 15.0) + 10.0), d = 30.0 * t * t * (t - 1.0) * (t - 1.0);
        // A corner's number is made of one for each axis, so eight corners need six of those.
        const uint3 low = uint3(int3(cell)) * uint3(0x9e3779b1u, 0x85ebca77u, 0xc2b2ae3du), high = low + uint3(0x9e3779b1u, 0x85ebca77u, 0xc2b2ae3du);
        const uint own = start + uint(k) * 0x9e3779b9u;
        float here = 0.0;
        float3 slope = 0.0;
        [ForceUnroll] for (uint c = 0u; c < 8u; ++c) {
            const bool3 far = bool3((c & 1u) != 0u, (c & 2u) != 0u, (c & 4u) != 0u);
            uint h = (far.x ? high.x : low.x) ^ (far.y ? high.y : low.y) ^ (far.z ? high.z : low.z) ^ own;
            h ^= h >> 15u, h *= 0x2c1b3c6du, h ^= h >> 15u;
            const float3 leans = float3(uint3(h, h >> 10u, h >> 20u) & 1023u) * (2.0 / 1023.0) - 1.0;
            const float3 side = select(far, w, 1.0 - w), turn = select(far, d, -d);
            const float rise = dot(leans, t - select(far, float3(1.0), float3(0.0)));
            here += side.x * side.y * side.z * rise;
            slope += side.x * side.y * side.z * leans + rise * float3(turn.x * side.y * side.z, side.x * turn.y * side.z, side.x * side.y * turn.z);
        }
        o.value += share * seen * here;
        o.slope += share * often * seen * slope;
        o.lost += (1.0 - seen * seen) * (kRise * kRise * kSteep);
        at *= 2.0, width *= 2.0, share *= 0.5, often *= 2.0;
    }
    return o;
}

// sRGB's curve and its inverse, for each part of a colour: carried on above 1, and below 0 the same curve turned over. What
// should look like ink or paper on a picture multiplies the encoded colour: linear(encoded(colour) * paper).
public float3 encoded(float3 linear) {
    const float3 v = abs(linear);
    return sign(linear) * select(v <= 0.0031308, 12.92 * v, 1.055 * pow(max(v, 0.0031308), 1.0 / 2.4) - 0.055);
}
public float3 linear(float3 encoded) {
    const float3 v = abs(encoded);
    return sign(encoded) * select(v <= 0.04045, v / 12.92, pow((max(v, 0.04045) + 0.055) / 1.055, 2.4));
}

// ---- Numbers on a grid ------------------------------------------------------------------------------------------------

// A temperature, the height of a map, the density of a gas: numbers on a regular grid of one, two or three axes, still or
// over time, which a scene gives a field of Params (P.Field). `T` is float, float2, float3 or float4, as many as the
// column has to a place; a column of colours arrives as light.
//
//     struct Params { Field2<float> heat; float3 cold, hot; }
//     lerp(p.cold, p.hot, saturate(p.heat.at(at.own.xy) / 100.0))
//
// at(place) takes a place in the axes' own units, metres or degrees as the scene has them, and mixes the samples round it;
// past the ends it goes on as the scene says. sample(index) is a sample itself. Both are of the frame's own moment. What
// is steep (a colour, how much a gas glows) is worked out from the mixed numbers, not mixed itself.
//
// mean(place, width) is the mean over a cell that wide, in the axes' units: what a pixel wants that covers many places, or
// they glitter as the camera moves. mean(place, right, down) takes the two sides of a cell that is longer than wide, as a
// pixel of a floor far away is: how the place changes to the next pixel to the right and to the next one below. A field that
// a shader makes has smaller copies of itself for it; of any other a few places are read, enough for a cell of four by four of them.
//
// Several fields that a shader makes on one grid are read over one cell for less: cell(place, right, down) works out once
// which of their numbers it takes, and mean(cell, sampler) of each has the card mix them, whose weights go in steps of 1/256
// from one number to the next: enough for slopes and colours, too coarse for how high a thing stands.
public interface IFieldValue { static This of(float4 v); }
public extension float : IFieldValue { public static float of(float4 v) { return v.x; } }
public extension float2 : IFieldValue { public static float2 of(float4 v) { return v.xy; } }
public extension float3 : IFieldValue { public static float3 of(float4 v) { return v.xyz; } }
public extension float4 : IFieldValue { public static float4 of(float4 v) { return v; } }

public struct Field1<T : IFieldValue> {
    internal FieldGrid grid;
    public __init(FieldGrid grid) { this.grid = grid; }  // for the engine
    public T at(float place) { return T.of(grid.at<1>(float3(place, 0.0, 0.0))); }
    // For a scalar column, at a continuous sample index: its value by its own rule and change per step.
    public float2 reading(float index) { return grid.reading<1>(float2(index, 0.0), 0).xy; }
    public T sample(int index) { return T.of(grid.sample<1>(int3(index, 0, 0))); }
    public T mean(float place, float width) { return T.of(grid.mean<1>(float2(place, 0.0), float2(width, 0.0), float2(0.0))); }
    public property int count { get { return grid.count.x; } }
    public property float first { get { return grid.first.x; } }  // the place of sample 0
    public property float step { get { return grid.step.x; } }    // from one to the next
}
public struct Field2<T : IFieldValue> {
    internal FieldGrid grid;
    public __init(FieldGrid grid) { this.grid = grid; }
    public T at(float2 place) { return T.of(grid.at<2>(float3(place, 0.0))); }
    // As on one axis: (value, change per x step, change per y step). A map can close x at its own period.
    public float3 reading(float2 index, int around = 0) { return grid.reading<2>(index, around); }
    public T sample(int2 index) { return T.of(grid.sample<2>(int3(index, 0))); }
    public T mean(float2 place, float width) { return T.of(grid.mean<2>(place, float2(width, 0.0), float2(0.0, width))); }
    public T mean(float2 place, float2 right, float2 down) { return T.of(grid.mean<2>(place, right, down)); }
    public FieldCell cell(float2 place, float2 right, float2 down) { return grid.cell(place, right, down); }
    public T mean(FieldCell cell, Sampler sampler) { return T.of(grid.mean(cell, sampler)); }
    public property int2 count { get { return grid.count.xy; } }
    public property float2 first { get { return grid.first.xy; } }
    public property float2 step { get { return grid.step.xy; } }
}
public struct Field3<T : IFieldValue> {
    internal FieldGrid grid;
    public __init(FieldGrid grid) { this.grid = grid; }
    public T at(float3 place) { return T.of(grid.at<3>(place)); }
    public T sample(int3 index) { return T.of(grid.sample<3>(index)); }
    public property int3 count { get { return grid.count; } }
    public property float3 first { get { return grid.first; } }
    public property float3 step { get { return grid.step; } }
}

// A cell of a field with smaller copies, as places of the two of them that it is read from.
public struct FieldCell {
    internal float2 first, step;  // the first place it is read at, in numbers from the grid's first, and from it to the next
    internal int many, level;     // how many places; the larger of the two copies
    internal float share;         // how much the smaller one counts
    internal float2 place, right, down;
}

// A rule that the script says once: a function of 1 to 4 numbers that it gives for this field, `way=lambda x, y, t: ...`, and by which
// it may move things too. Asked where you like, as often as you like: p.way.at(float3(x, y, at.seconds)). What the function reads of the
// scene, and the time, are as they are in the frame. T is float, float2, float3 or float4; [Color] is for one that gives colours.
public struct Formula1<T : IFieldValue> {
    internal FormulaCall call;
    public __init(FormulaCall call) { this.call = call; }  // for the engine, as the next
    public T at(float at) { return T.of(call.at(float4(at, 0.0, 0.0, 0.0))); }
    public property bool given { get { return call.which >= 0; } }  // whether the script gives one: a field may be None
}
public struct Formula2<T : IFieldValue> {
    internal FormulaCall call;
    public __init(FormulaCall call) { this.call = call; }
    public T at(float2 at) { return T.of(call.at(float4(at, 0.0, 0.0))); }
    public property bool given { get { return call.which >= 0; } }
}
public struct Formula3<T : IFieldValue> {
    internal FormulaCall call;
    public __init(FormulaCall call) { this.call = call; }
    public T at(float3 at) { return T.of(call.at(float4(at, 0.0))); }
    public property bool given { get { return call.which >= 0; } }
}
public struct Formula4<T : IFieldValue> {
    internal FormulaCall call;
    public __init(FormulaCall call) { this.call = call; }
    public T at(float4 at) { return T.of(call.at(at)); }
    public property bool given { get { return call.which >= 0; } }
}
// For the engine: which of the shader's formulas, a number that the compiler knows. Their code is in the kernel round the author's type,
// which this module is linked with (cpp/shaderc's wrapper.h): so nothing is left of the choice, and a formula can be handed on.
public struct FormulaCall {
    internal int which;
    public __init(int which) { this.which = which; }
    internal float4 at(float4 x) { return PldFormulas.at(which, x); }
}
public interface IPldFormulas { static float4 at(int which, float4 x); }
public struct PldNoFormulas : IPldFormulas { public static float4 at(int which, float4 x) { return 0.0; } }
public extern struct PldFormulas : IPldFormulas = PldNoFormulas;

// For the engine: a column at a frame's moment, between two of its samples (cpp/scene's description.h FieldForm). It is
// mixed here and not by a sampler, whose weights have 8 bits: steps show as soon as a camera goes in.
public struct FieldGrid {
    internal Tex2D now, next, from, to;
    internal int3 count;
    internal float3 first, step;
    internal uint form;
    internal float share, seconds;
    internal int across;

    public __init(uint4 countForm, uint4 firstShare, uint4 stepSeconds, uint across, Tex2D now, Tex2D next, Tex2D from, Tex2D to) {
        this.count = int3(countForm.xyz);
        this.form = countForm.w;
        this.first = asfloat(firstShare.xyz);
        this.share = asfloat(firstShare.w);
        this.step = asfloat(stepSeconds.xyz);
        this.seconds = asfloat(stepSeconds.w);
        this.across = int(across);
        this.now = now;
        this.next = next;
        this.from = from;
        this.to = to;
    }

    static const uint kMixed = 1u, kCubic = 2u, kFollowed = 3u;  // of the two lowest bits
    static const uint kNearest = 4u, kLight = 8u, kEncoded = 16u, kCopied = 1u << 11;
    static const uint kNumbers = 0u;

    // Sample `i` of `n` along an axis, whose ends are the scene's to say: 0 keeps the end's, 1 runs back, 2 starts again.
    static int within(int i, int n, uint past) {
        if (past == 0u) return clamp(i, 0, n - 1);
        const int round = past == 2u ? n : max(2 * (n - 1), 1);
        int r = i - i / round * round;  // `%` of a number below 0 is no fixed thing on Vulkan: an L4 takes it as unsigned
        if (r < 0) r += round;
        return past == 2u ? r : min(r, round - r);
    }
    int3 within<let D : int>(int3 i) {
        int3 o = int3(within(i.x, count.x, form >> 5 & 3u), 0, 0);
        if (D > 1) o.y = within(i.y, count.y, form >> 7 & 3u);
        if (D > 2) o.z = within(i.z, count.z, form >> 9 & 3u);
        return o;
    }
    // Where it lies (cpp/eval's tables.h GridTexture).
    float4 load<let D : int>(Tex2D t, int3 i) {
        int2 texel = i.xy;
        if (D < 3 || count.z == 1) texel = int2(i.x & 16383, i.y & 16383) + int2(count.x * (i.y >> 14), count.y * (i.x >> 14));
        else texel += count.xy * int2(i.z % across, i.z / across);
        return t.Load(int3(texel, 0));
    }
    // A scalar reading in steps. Each curved texel holds (value, x, y, xy) per step, in that order.
    // A curved 2D flow has two such texels per place, side by side (packed in rows of at most 16384).
    static const uint kCurve = 1u << 12, kOtherCurve = 1u << 13, kPair = 1u << 14;
    int2 pairIndex(int2 i, int part) {
        const int x = 2 * i.x + part;
        const int2 at = count.x <= 8192 && count.y <= 16384 ? int2(x, i.y)
            : int2((x + 2 * count.x * i.y) & 16383, (x + 2 * count.x * i.y) >> 14);
        return at;
    }
    float4 original<let D : int>(Tex2D t, int3 i, uint kind) {
        if (D == 2 && (form & kPair) != 0u && kind == kNumbers)
            return float4(t.Load(int3(pairIndex(i.xy, 0), 0)).x, t.Load(int3(pairIndex(i.xy, 1), 0)).x, 0.0, 1.0);
        return load<D>(t, i);
    }
    float4 corner(Tex2D t, int2 i, int part) {
        const int2 texel = part >= 0 ? pairIndex(i, part) : (i & 16383) + count.xy * (i.yx >> 14);
        const float4 v = t.Load(int3(texel, 0));
        return part == -2 || part == -4 ? v.yxxx : v;
    }

    // A map may close an axis earlier or where it would otherwise stop. Only at the two columns
    // either side of that seam do the stored slopes no longer apply. Rebuild those from their neighbours.
    static float limited(float a, float b, float c, float d, float e, int before, int after) {
        if (before == 0) return after == 0 ? 0.0 : d - c;
        if (after == 0) return c - b;
        const float u = b - a, v = c - b, w = d - c, x = e - d;
        const float l = before > 1 && ((u > 0.0 && w < 0.0) || (u < 0.0 && w > 0.0)) ? max(abs(u), abs(v)) : abs(v);
        const float r = after > 1 && ((x > 0.0 && v < 0.0) || (x < 0.0 && v > 0.0)) ? max(abs(x), abs(w)) : abs(w);
        const float m = 3.0 * min(l, r);
        return clamp(0.5 * (v + w), -m, m);
    }
    // For a map's seam only x changes: the stored y slopes are still good. For a flow so
    // large that two texels per place do not fit, recover both axes from its original channels.
    float4 rebuilt(Tex2D t, int2 i, int part, int period, float4 v) {
        const uint px = period > 0 ? 2u : (form >> 5) & 3u, py = (form >> 7) & 3u;
        const int nx = period > 0 ? period : count.x;
        const int l = px == 0u ? i.x : 2, r = px == 0u ? nx - 1 - i.x : 2;
        const int b = py == 0u ? i.y : 2, u = py == 0u ? count.y - 1 - i.y : 2;
        float sx[5], sy[5], row[25];
        int xs[5];
        for (int k = 0; k < 5; ++k) xs[k] = within(i.x + k - 2, nx, px);
        for (int j = 0; j < 5; ++j) {
            const int y = within(i.y + j - 2, count.y, py);
            for (int k = 0; k < 5; ++k) {
                const float4 a = corner(t, int2(xs[k], y), part);
                row[j * 5 + k] = a.x;
                if (j == 2) sy[k] = a.z;
            }
            const int base = j * 5;
            sx[j] = limited(row[base], row[base+1], row[base+2], row[base+3], row[base+4], l, r);
        }
        if (part <= -3) {
            for (int j = 0; j < 5; ++j)
                sy[j] = limited(row[j], row[j+5], row[j+10], row[j+15], row[j+20], b, u);
            v.z = sy[2];
        }
        v.y = sx[2];
        v.w = 0.5 * (limited(sx[0], sx[1], sx[2], sx[3], sx[4], b, u) + limited(sy[0], sy[1], sy[2], sy[3], sy[4], l, r));
        return v;
    }
    // One cubic, returning its value and derivative. The two end samples are exact.
    static float2 hermite(float2 a, float2 b, float f) {
        const float d = b.x - a.x, m = a.y, n = b.y;
        const float q = 3.0 * d - 2.0 * m - n, r = m + n - 2.0 * d;
        return f == 0.0 ? a : f == 1.0 ? b : float2(a.x + f * (m + f * (q + f * r)), m + f * (2.0 * q + f * (3.0 * r)));
    }
    static float4 xCubic(float4 a, float4 b, float f) {
        return float4(hermite(a.xy, b.xy, f), hermite(a.zw, b.zw, f));
    }
    float3 patch<let D : int>(Tex2D t, float2 q, int around, bool curve, int part) {
        const uint px = around > 0 ? 2u : (form >> 5) & 3u, py = (form >> 7) & 3u;
        const int nx = around > 0 ? min(around, count.x) : count.x;
        const int period = around > 0 && (nx != count.x || ((form >> 5) & 3u) != 2u) ? nx : 0;
        q = clamp(q, -1e9, 1e9);
        const float2 last = float2(nx - 1, count.y - 1);
        const bool2 pad = bool2(px == 0u, py == 0u);
        const float2 p = select(pad, clamp(q, 0.0, last), q);
        const float2 low = select(pad, min(floor(p), max(last - 1.0, 0.0)), floor(p)), f = p - low;
        const int2 i = int2(low);
        const int2 a = int2(within(i.x, nx, px), D == 1 ? 0 : within(i.y, count.y, py));
        const int2 b = int2(within(i.x + 1, nx, px), D == 1 ? 0 : within(i.y + 1, count.y, py));
        float3 r;
        if (curve) {
            const float x = px == 1u && b.x < a.x ? -1.0 : 1.0, y = py == 1u && b.y < a.y ? -1.0 : 1.0;
            const float4 signs = float4(1.0, x, y, x * y);
            float4 v0 = corner(t, a, part), v1 = corner(t, int2(b.x, a.y), part);
            float4 v2 = 0.0, v3 = 0.0;
            if (D == 2) {
                v2 = corner(t, int2(a.x, b.y), part);
                v3 = corner(t, b, part);
                // Keep one exceptional stencil in the shader, not four copies of it in the common path.
                if (part <= -3 || period > 0) {
                    for (int j = 0; j < 4; ++j) {
                        const int2 at = int2((j & 1) != 0 ? b.x : a.x, j >= 2 ? b.y : a.y);
                        if (part > -3 && at.x >= 2 && at.x + 2 < period) continue;
                        const float4 value = rebuilt(t, at, part, period, j == 0 ? v0 : j == 1 ? v1 : j == 2 ? v2 : v3);
                        if (j == 0) v0 = value;
                        else if (j == 1) v1 = value;
                        else if (j == 2) v2 = value;
                        else v3 = value;
                    }
                }
            }
            const float4 u = xCubic(v0 * signs, v1 * signs, f.x);
            if (D == 1) r = float3(u.xy, 0.0);
            else {
                const float4 v = xCubic(v2 * signs, v3 * signs, f.x);
                const float2 h = hermite(u.xz, v.xz, f.y);
                r = float3(h.x, hermite(u.yw, v.yw, f.y).x, h.y);
            }
        } else {
            const float u = corner(t, a, part).x, v = corner(t, int2(b.x, a.y), part).x;
            const float w = D == 1 ? u : corner(t, int2(a.x, b.y), part).x, z = D == 1 ? v : corner(t, b, part).x;
            const float m = u + f.x * (v - u), n = w + f.x * (z - w);
            r = float3(m + f.y * (n - m), (v - u) + f.y * ((z - w) - (v - u)), n - m);
        }
        r.yz = select(p == q, r.yz, 0.0);
        return r;
    }
    public float3 reading<let D : int>(float2 q, int around) {
        if ((form & kNearest) != 0u) {
            int2 i = int2(floor(clamp(q, -1e9, 1e9) + 0.5));
            if (around > 0) i.x = within(i.x, min(count.x, around), 2u);
            return float3(load<D>(now, within<D>(int3(i, 0))).x, 0.0, 0.0);
        }
        // Visit just the textures this reading needs, through one patch evaluator. For each moment
        // the carried coordinates (or rate) come first, then the value with its two derivatives.
        const uint mode = form & 3u;
        const bool flow = mode == kFollowed, pair = (form & kPair) != 0u;
        const int aux = flow ? D : mode == kCubic ? 1 : 0;
        float3 a = 0.0, m = 0.0, x = 0.0, y = 0.0;
        for (int k = 0; k < 6; ++k) {
            const bool later = k > aux;
            const int j = later ? k - aux - 1 : k;
            const bool value = j == aux;
            Tex2D t = now;
            if (value) { if (later) t = next; }
            else { if (later) t = to; else t = from; }
            const bool curve = (form & (value ? kCurve : kOtherCurve)) != 0u;
            const int part = value || !flow || D == 1 ? -1 : pair ? j : curve ? -3 - j : -1 - j;
            const float2 p = value && flow ? q + float2(x.x, y.x) : q;
            float3 v = patch<D>(t, p, around, curve, part);
            if (!value) {
                if (flow) {
                    const float elapsed = (later ? 1.0 - share : -share) * seconds;
                    if (j == 0) x = v * (elapsed / step.x);
                    else y = v * (elapsed / step.y);
                } else if (later) y = v;
                else m = v;
            } else {
                if (flow) v.yz += v.y * x.yz + v.z * y.yz;
                if (mode == 0u) return v;
                if (!later) a = v;
                else {
                    if (mode != kCubic) return a + (v - a) * share;
                    const float left = 1.0 - share;
                    return a + ((v - a) * (share * share * (3.0 - 2.0 * share)) + share * left * seconds * (m * left - y * share));
                }
            }
        }
        return a;
    }

    // A colour counts by its alpha.
    static float4 weighed(float4 v, uint kind) { return (kind & kLight) != 0u ? float4(v.rgb * v.a, v.a) : v; }
    static float4 between(float4 x, float4 y, float w) { return x + (y - x) * w; }

    // At a place in samples from the first one, the numbers that `kind` says.
    float4 mixed<let D : int>(Tex2D t, float3 place, uint kind) {
        const float3 q = clamp(place, -1e9, 1e9);
        if ((kind & kNearest) != 0u) return load<D>(t, within<D>(int3(floor(q + 0.5))));
        const float3 low = floor(q), w = q - low;
        const int3 a = within<D>(int3(low)), b = within<D>(int3(low) + 1);
        float4 o = between(weighed(load<D>(t, a), kind), weighed(load<D>(t, int3(b.x, a.y, a.z)), kind), w.x);
        if (D > 1) o = between(o, between(weighed(load<D>(t, int3(a.x, b.y, a.z)), kind), weighed(load<D>(t, int3(b.x, b.y, a.z)), kind), w.x), w.y);
        if (D > 2) {
            const float4 u = between(weighed(load<D>(t, int3(a.x, a.y, b.z)), kind), weighed(load<D>(t, int3(b.x, a.y, b.z)), kind), w.x);
            const float4 v = between(weighed(load<D>(t, int3(a.x, b.y, b.z)), kind), weighed(load<D>(t, b), kind), w.x);
            o = between(o, between(u, v, w.y), w.z);
        }
        return o;
    }
    // Only the two components of a curved flow occupy two texels. Keep the ordinary mix (including
    // a moved value's sample()) free of this branch at each of its corners.
    float3 flowAt<let D : int>(Tex2D t, float3 q) {
        if (D != 2 || (form & kPair) == 0u) return mixed<D>(t, q, kNumbers).xyz;
        const float2 p = clamp(q.xy, -1e9, 1e9), f = p - floor(p);
        const int3 a = within<2>(int3(int2(floor(p)), 0)), b = within<2>(int3(int2(floor(p)) + 1, 0));
        return between(between(original<2>(t, a, kNumbers), original<2>(t, int3(b.x, a.y, 0), kNumbers), f.x),
                       between(original<2>(t, int3(a.x, b.y, 0), kNumbers), original<2>(t, b, kNumbers), f.x), f.y).xyz;
    }
    // The same in level `l` of a texture's smaller copies (cpp/eval's tables.h GridCopies), 0 the numbers themselves.
    static int before(int n, int l) {
        const int whole = 2 << int(firstbithigh(uint(max(n - 1, 1))));
        return whole - (2 * whole >> l);
    }
    float4 copied<let D : int>(Tex2D t, float2 place, uint kind, int l) {
        const int2 n = ((count.xy - 1) >> l) + 1;
        const int2 corner = l == 0 ? int2(0) : count.x >= count.y ? int2(before(count.x, l), count.y) : int2(count.x, before(count.y, l));
        const float2 q = (clamp(place, -1e9, 1e9) + 0.5) / float(1 << l) - 0.5;
        const float2 low = floor((kind & kNearest) != 0u ? q + 0.5 : q), w = q - low;
        const uint pastX = form >> 5 & 3u, pastY = form >> 7 & 3u;
        const int2 a = corner + int2(within(int(low.x), n.x, pastX), D > 1 ? within(int(low.y), n.y, pastY) : 0);
        const float4 v = weighed(t.Load(int3(a, 0)), kind);
        if ((kind & kNearest) != 0u) return v;
        const int2 b = corner + int2(within(int(low.x) + 1, n.x, pastX), D > 1 ? within(int(low.y) + 1, n.y, pastY) : 0);
        float4 o = between(v, weighed(t.Load(int3(b.x, a.y, 0)), kind), w.x);
        if (D > 1) o = between(o, between(weighed(t.Load(int3(a.x, b.y, 0)), kind), weighed(t.Load(int3(b, 0)), kind), w.x), w.y);
        return o;
    }
    static const int kMostProbes = 8, kSide = 4;
    FieldCell cell(float2 place, float2 right, float2 down) {
        FieldCell c;
        c.place = place, c.right = right, c.down = down;
        const float2 q = (place - first.xy) / step.xy, r = right / step.xy, d = down / step.xy;
        const float x = length(r), y = length(d), longer = max(x, y), shorter = max(min(x, y), 1.0);
        c.many = clamp(int(ceil(longer / shorter - 0.1)), 1, kMostProbes);
        c.step = (x >= y ? r : d) / float(c.many);
        c.first = q - c.step * (0.5 * float(c.many - 1));
        const int last = int(firstbithigh(uint(max(max(count.x, count.y) - 1, 1)))) + 1;
        const float level = clamp(log2(max(shorter, longer / float(c.many))), 0.0, float(last));
        c.level = min(int(level), last - 1);
        c.share = level - float(c.level);
        return c;
    }
    // One place of one copy, mixed by the card; across the seam of a field that starts again, by hand.
    float4 mixedByCard<let D : int>(Tex2D t, float2 place, int l, Sampler s, float2 extent) {
        const int2 n = ((count.xy - 1) >> l) + 1;
        const uint2 past = uint2(form >> 5 & 3u, form >> 7 & 3u);
        float2 q = (place + 0.5) / float(1 << l) - 0.5;
        if (past.x == 2u) q.x -= floor(q.x / float(n.x)) * float(n.x);
        if (past.y == 2u) q.y -= floor(q.y / float(n.y)) * float(n.y);
        if (past.x == 0u) q.x = clamp(q.x, 0.0, float(n.x - 1));
        if (past.y == 0u) q.y = clamp(q.y, 0.0, float(n.y - 1));
        if (any(q < 0.0) || any(q > float2(n - 1))) return copied<D>(t, place, form, l);
        const int2 corner = l == 0 ? int2(0) : count.x >= count.y ? int2(before(count.x, l), count.y) : int2(count.x, before(count.y, l));
        return t.SampleLevel(s, (float2(corner) + q + 0.5) / extent, 0.0);
    }
    float4 mean(FieldCell c, Sampler s) {
        if ((form & (kCopied | kNearest | kLight)) != kCopied || (form & 3u) != 0u) return mean<2>(c.place, c.right, c.down);
        const int most = max(count.x, count.y), end = before(most, int(firstbithigh(uint(max(most - 1, 1)))) + 1) + 1;  // of the texture
        const float2 extent = float2(count.x >= count.y ? int2(max(count.x, end), count.y + (count.y + 1) / 2) : int2(count.x + (count.x + 1) / 2, max(count.y, end)));
        float4 all = 0.0;
        for (int i = 0; i < kMostProbes && i < c.many; ++i) {
            const float2 p = c.first + c.step * float(i);
            float4 v = mixedByCard<2>(now, p, c.level, s, extent);
            if (c.share > 0.0) v = between(v, mixedByCard<2>(now, p, c.level + 1, s, extent), c.share);
            all += v;
        }
        return told(all / float(c.many));
    }
    [ForceInline] float4 mean<let D : int>(float2 place, float2 right, float2 down) {
        const float2 q = (place - first.xy) / step.xy, r = right / step.xy, d = down / step.xy;
        const float x = length(r), y = length(d), longer = max(x, y);
        if (!(longer > 1.0)) return at<D>(float3(place, 0.0));
        float4 all = 0.0;
        if ((form & kCopied) == 0u) {
            const int across = clamp(int(ceil(x)), 1, kSide), below = clamp(int(ceil(y)), 1, kSide);
            for (int j = 0; j < kSide && j < below; ++j)
                for (int i = 0; i < kSide && i < across; ++i)
                    all += weighed(atSamples<D>(float3(q + r * ((float(i) + 0.5) / float(across) - 0.5) + d * ((float(j) + 0.5) / float(below) - 0.5), 0.0)), form);
            all /= float(across * below);
            if ((form & kLight) != 0u) all.rgb /= all.a > 0.0 ? all.a : 1.0;
            return all;
        }
        // Probes one after another along the longer side, each as wide as the other.
        const float shorter = D > 1 ? max(min(x, y), 1.0) : longer;
        const float2 along = x >= y ? r : d;
        const int probes = clamp(int(ceil(longer / shorter - 0.1)), 1, kMostProbes);
        const int last = int(firstbithigh(uint(max(count.x, count.y) - 1))) + 1;
        const float level = clamp(log2(max(shorter, longer / float(probes))), 0.0, float(last));
        const int low = min(int(level), last - 1);
        const float w = (form & kNearest) != 0u ? floor(level - float(low) + 0.5) : level - float(low);
        for (int i = 0; i < kMostProbes && i < probes; ++i) {
            const float2 p = q + along * ((float(i) + 0.5) / float(probes) - 0.5);
            all += between(copied<D>(now, p, form, low), copied<D>(now, p, form, low + 1), w);
        }
        return told(all / float(probes));
    }
    float4 told(float4 v) {
        if ((form & kLight) != 0u) v.rgb /= v.a > 0.0 ? v.a : 1.0;
        if ((form & kEncoded) != 0u) v.rgb = linear(v.rgb);
        return v;
    }
    // The cubic through x and y whose slopes there are a and b a second.
    float4 curved(float4 x, float4 y, float4 a, float4 b) {
        const float w = share;
        return x + (y - x) * (w * w * (3.0 - 2.0 * w)) + w * (1.0 - w) * (a * seconds * (1.0 - w) - b * seconds * w);
    }

    [ForceInline] float4 at<let D : int>(float3 place) { return atSamples<D>((place - first) / step); }
    [ForceInline] float4 atSamples<let D : int>(float3 q) {  // in samples from the first one
        const uint mode = form & 3u;
        float4 v;
        if (mode == kFollowed) {
            // What was at x a while ago, and what will be: each sample is carried along its own flow, then they are mixed.
            const float3 was = flowAt<D>(from, q), is = flowAt<D>(to, q);
            v = between(mixed<D>(now, q - was * (share * seconds) / step, form), mixed<D>(next, q + is * ((1.0 - share) * seconds) / step, form), share);
        } else {
            v = mixed<D>(now, q, form);
            if (mode != 0u) {
                const float4 y = mixed<D>(next, q, form);
                v = mode == kCubic ? curved(v, y, mixed<D>(from, q, kNumbers), mixed<D>(to, q, kNumbers)) : between(v, y, share);
            }
        }
        return told(v);
    }
    [ForceInline] float4 sample<let D : int>(int3 index) {
        const int3 i = within<D>(index);
        const uint mode = form & 3u;
        float4 v = weighed(load<D>(now, i), form);
        if (mode != 0u) {
            float4 y = weighed(load<D>(next, i), form);
            float4 a = 0.0, b = 0.0;
            if (mode != kMixed) {
                a = original<D>(from, i, kNumbers);
                b = original<D>(to, i, kNumbers);
            }
            if (mode == kFollowed) {
                v = mixed<D>(now, float3(i) - a.xyz * (share * seconds) / step, form);
                y = mixed<D>(next, float3(i) + b.xyz * ((1.0 - share) * seconds) / step, form);
            }
            v = mode == kCubic ? curved(v, y, a, b) : between(v, y, share);
        }
        return told(v);
    }
}

// ---- Data: one texel of a field, a generated texture, or a table of instances --------------------------------------

// `Texel` is float, float2, float4, uint, uint2 or uint4; the engine rounds it to the texture it is stored in. A table of instances is `count` records of `k` texels each.
public interface IDataTexel {
    associatedtype Params;
    associatedtype Texel : ITexelElement;
    static Texel eval(Params p, uint2 xy, uint2 extent, uint seed);
}

// ---- The whole frame ------------------------------------------------------------------------------------------------

// The frame's colours are linear light with white at 1. A lamp or a glint is some tens of times brighter, and a colour
// outside sRGB has a part a little below 0: an effect keeps what it does not mean to change, and guards a power or a root
// of its own. The camera's bloom and grade come before an author's effects, and the grain after them.

// A pixel of the frame. The same film is drawn at many sizes, a preview's and a master's: what should look the same in
// all of them is measured in the frame's units, as everything in the scene is, and not in pixels.
public struct FramePoint {
    public float2 position;  // the pixel's centre in the frame's units, from the middle of the frame, y up
    public float step;       // a pixel's side in those units
    public int2 pixel;       // from the upper left
    public int2 extent;      // the frame, in pixels

    // Where it is for Picture.sample: (0, 0) to (1, 1) from the frame's upper left corner.
    public property float2 uv {
        get { return (float2(pixel) + 0.5) / float2(extent); }
    }

    // For the engine: `height` is the frame's, in its units.
    public __init(int2 pixel, int2 extent, float height) {
        this.pixel = pixel;
        this.extent = extent;
        this.step = height / float(extent.y);
        this.position = (float2(pixel) + 0.5 - 0.5 * float2(extent)) * float2(step, -step);
    }
    // Of a pass whose picture has another size than the `frame`, and perhaps not quite its shape.
    public __init(int2 pixel, int2 extent, int2 frame, float height) {
        this.pixel = pixel;
        this.extent = extent;
        this.step = height / float(extent.y);
        this.position = ((float2(pixel) + 0.5) / float2(extent) - 0.5) * height * float2(float(frame.x) / float(frame.y), -1.0);
    }
}

// From a pixel's own colour.
public interface IFrameEffect {
    associatedtype Params;
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed);
}

// From the pixels round it too, as far as the reach the scene declares, which may be measured in either.
public struct FrameIn {
    internal Tex2D frame;
    internal int2 centre;
    internal int2 last;  // extent - 1
    internal int reach;

    // For the engine.
    public __init(Tex2D frame, int2 centre, int2 extent, int reach) {
        this.frame = frame;
        this.centre = centre;
        this.last = extent - 1;
        this.reach = reach;
    }
    // The colour `offset` pixels away; beyond the reach or the frame's edge, that of the nearest pixel within.
    public float4 load(int2 offset) {
        const int2 d = clamp(offset, int2(-reach), int2(reach));
        return frame.Load(int3(clamp(centre + d, int2(0), last), 0));
    }
}
public interface IFrameFilter {
    associatedtype Params;
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed);
}

// ---- Several passes -------------------------------------------------------------------------------------------------

// A shader may run several times over, each pass reading what the pass before it wrote, all of it: a wide blur or a glow, a
// flood of distances, a pattern that grows or flows. `passes` says how often, from the values and from the size of what
// is made. The last pass gives the shader's result. What the others write is for the next one alone and may be
// any finite number, as large as you like for "nothing yet": a texture's passes in 32 bits a number, a frame's in 16 (up to
// 65504), which tell no two pixels apart past 2048, so there keep how far a thing is and not where.
public static const int kMostPasses = 4096;

public struct Pass {
    public int index;  // from 0
    public int count;
    public property bool first { get { return index == 0; } }
    public property bool last { get { return index == count - 1; } }
    public __init(int index, int count) { this.index = index; this.count = count; }
}

// The frame, or what a pass before made of it.
public struct Picture {
    internal Tex2D texture;
    public int2 extent;

    // For the engine.
    public __init(Tex2D texture, int2 extent) {
        this.texture = texture;
        this.extent = extent;
    }
    // Beyond the edge, the nearest pixel within.
    public float4 load(int2 pixel) { return texture.Load(int3(clamp(pixel, int2(0), extent - 1), 0)); }
    // Between pixels, (0, 0) to (1, 1) from the upper left corner: FramePoint.uv.
    public float4 sample(Sampler sampler, float2 uv) { return texture.SampleLevel(sampler, uv, 0.0); }
}

// What the pass before wrote of a texture. In the first pass there is none: its extent is 0, and it reads as 0.
public struct Texels<T : ITexelElement> {
    internal DescriptorHandle<Texture2D<T>> texture;
    public int2 extent;

    // For the engine.
    public __init(DescriptorHandle<Texture2D<T>> texture, int2 extent) {
        this.texture = texture;
        this.extent = extent;
    }
    // Beyond the edge, the nearest texel within.
    public T load(int2 texel) {
        T v = T(T.Element(0));
        if (extent.x > 0) v = texture.Load(int3(clamp(texel, int2(0), extent - 1), 0));
        return v;
    }
}
// Between texels, where a texel's own middle is a half past its number: what flows to a texel came from between others.
public extension Texels<float> {
    public float between(float2 place) {
        const float2 f = frac(place - 0.5);
        const int2 q = int2(floor(place - 0.5));
        return lerp(lerp(load(q), load(q + int2(1, 0)), f.x), lerp(load(q + int2(0, 1)), load(q + 1), f.x), f.y);
    }
}
public extension Texels<float2> {
    public float2 between(float2 place) {
        const float2 f = frac(place - 0.5);
        const int2 q = int2(floor(place - 0.5));
        return lerp(lerp(load(q), load(q + int2(1, 0)), f.x), lerp(load(q + int2(0, 1)), load(q + 1), f.x), f.y);
    }
}
public extension Texels<float4> {
    public float4 between(float2 place) {
        const float2 f = frac(place - 0.5);
        const int2 q = int2(floor(place - 0.5));
        return lerp(lerp(load(q), load(q + int2(1, 0)), f.x), lerp(load(q + int2(0, 1)), load(q + 1), f.x), f.y);
    }
}

// The whole frame. `before` is the frame too in the first pass. It states no reach.
public interface IFramePasses {
    associatedtype Params;
    // `extent` is the frame, in pixels, and `step` a pixel's side in the frame's units.
    static int passes(Params p, int2 extent, float step);
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed);
}

// A texture. `extent` is the pass's own.
public interface IDataPasses {
    associatedtype Params;
    associatedtype Texel : ITexelElement;
    static int passes(Params p, int2 extent);
    static Texel eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<Texel> before, uint seed);
}

// Beside either: the size of what a pass writes, for one that shrinks a picture and grows it again. It is asked for all
// but the last, whose size is the result's, `extent`; with it a shader has kMostSizedPasses at most.
public static const int kMostSizedPasses = 64;
public interface IPassSize {
    associatedtype Params;
    static int2 size(Params p, Pass pass, int2 extent);
}

// ---- A 2D paint --------------------------------------------------------------------------------------------------------

// A point of a shape. ...X and ...Y are the change over the area that the answer is for, to the right and below. The engine also asks for
// points outside the shape, and may keep what it gets and move or scale it with the shape.
public struct PaintPoint {
    public float2 position, positionX, positionY;  // in the shape's own coordinates, y up
    public float2 box, boxX, boxY;                 // (0, 0) to (1, 1) is its box, from its lowest x and y
    // kReadsStroke: on a stroke, how far along the path the point lies, the path's length and the stroke's width there, in
    // the shape's units, and how far from the stroke's middle: -1 at its right edge, 1 at its left. The steps are per
    // pixel to the right and below. All 0 on a fill.
    public float along, length, width, across;
    public float2 alongStep, acrossStep;
    public float steps;                            // for the engine: how many of ...X and ...Y go to a pixel

    // For the engine: of a fill.
    public __init(float2 position, float2 positionX, float2 positionY, float2 box, float2 boxX, float2 boxY) {
        this.position = position;
        this.positionX = positionX;
        this.positionY = positionY;
        this.box = box;
        this.boxX = boxX;
        this.boxY = boxY;
        this.along = this.length = this.width = this.across = 0.0;
        this.alongStep = this.acrossStep = float2(0.0);
        this.steps = 1.0;
    }
    // The side of the area that the answer is for, in the units of `position`: what a pattern is compared with, resolved(period, at.step).
    // A part of a pixel, since a pixel is asked at several places.
    public property float step {
        get { return sqrt(max(dot(positionX, positionX), dot(positionY, positionY))); }  // `length` is a stroke's here
    }
    // The side of a whole pixel: a line two pixels wide is 2.0 * at.pixel.
    public property float pixel { get { return steps * step; } }
    // A picture that fills the box upright, filtered to what the answer is for.
    public float4 sample(Tex2D texture, Sampler sampler) {
        return texture.SampleGrad(sampler, float2(box.x, 1.0 - box.y), float2(boxX.x, -boxX.y), float2(boxY.x, -boxY.y));
    }
}
public static const uint kReadsStroke = 32u;

// The colour is sRGB-encoded and premultiplied, 0 to 1; the shape's opacity is the engine's to apply. [Color] fields arrive
// sRGB-encoded too, and so do a [Color] Tex2D's and a column's of colours: linear() and encoded() lead to light and back.
// A pixel is asked at four of its places, and at sixteen where they or the pixels beside it say that an edge goes by; the picture is
// their mean. `reads` is 0, or kAskedOnce for a paint that draws its own edges a pixel wide and is asked in the middle of each alone;
// one that asks for kReadsStroke is refused until strokes tell it.
public interface IPaint {
    associatedtype Params;
    static const uint reads;
    static float4 eval(Params p, PaintPoint at, uint seed);
}

// ---- A surface's material -----------------------------------------------------------------------------------------

// What a material reads of the mesh beyond its shape. A mesh that lacks one is refused by name when the film is built.
public static const uint kReadsUv = 1u;
public static const uint kReadsUv2 = 2u;
public static const uint kReadsColor = 4u;
public static const uint kReadsValue = 8u;
// Of a painted surface or a paint whose code draws its own edges a pixel wide, by `at.pixel` or an Amount: it is asked at one place a pixel. Else
// where its answers change within a pixel it is asked at up to 16 of its places, and the picture is their mean.
public static const uint kAskedOnce = 16u;

// A normal, and how much the ones it stands for differ inside the pixel: the mean square of their angle to it, over all
// directions. A polished surface whose spread is left out sparkles.
public struct SpreadNormal {
    public float3 direction;  // in the scene; its length does not matter
    public float spread;
}

// A point of a surface. ...X and ...Y are the change to the next pixel to the right and below.
public struct MaterialPoint {
    public float3 position, positionX, positionY;  // in the scene, metres
    public float3 own, ownX, ownY;                 // in the surface's own space: a pattern of it moves with the surface
    public float3 normal, normalX, normalY;        // unit, towards the viewer
    public float3 flatNormal;                      // the triangle's, likewise
    public float3 toEye;                           // unit, back to who sees the point: the camera, or a mirror
    public bool front;                             // the side the triangle faces
    public bool cut;                               // it lies inside the thing, where that is cut open: `own` is the place there, and
                                                   // what is read of the mesh is 0
    public bool insideGiven;                       // then: `inside=` is stated, and `base` is that colour
    public float2 uv, uvX, uvY;                    // kReadsUv
    public float2 uv2, uv2X, uv2Y;                 // kReadsUv2
    public float4 color, colorX, colorY;           // kReadsColor
    public float value, valueX, valueY;            // kReadsValue
    public float3 base;                            // the surface's own `color=`, linear
    public float frame;                            // the metres that the picture's height covers at this distance: a pattern of a
                                                   // width that is a share of it looks alike near and far, in a preview and a master
    // For the engine: the mesh's tangent in the scene, and its (u, v)'s hand, 1 or -1, turned over by a transform that
    // mirrors; its triangle's own where the mesh has none, and a hand of 0 where its (u, v) say no way.
    public float4 tangent;
    public float steps;                            // for the engine: how many of ...X and ...Y go to a pixel: 1, and 1024 where a
                                                   // place is asked for without its pixel (docs/doperpowers/specs/2026-12-25-materials-exactly.md)

    // The metres that a pixel covers here, along the way it covers most.
    public property float pixel { get { return steps * sqrt(max(dot(positionX, positionX), dot(positionY, positionY))); } }

    // noise() that goes with the surface, `often` times a unit of its own space, or as often as each part of it says along each axis:
    // at.noise(float3(1.0, 30.0, 30.0)) is the grain of wood along x. What is finer than the pixel fades. Another `number`, or a place
    // `moved`, is another cloud.
    public float noise(float3 often, int octaves = 5, float3 moved = 0.0, uint number = 0u) {
        return saturate(0.5 + rises(number, often * own + moved, finest(often), octaves).value);
    }
    internal float finest(float3 often) { return steps * sqrt(max(dot(often * ownX, often * ownX), dot(often * ownY, often * ownY))); }

    // The normal of a surface that such a noise raises and sinks, `high` metres from its lowest to its highest: hammered metal, plaster,
    // skin. metalRough(...).withNormal(at.uneven(40.0, 0.002)). What is finer than the pixel makes the surface rougher there, so it neither
    // sparkles nor turns smooth from afar.
    public SpreadNormal uneven(float3 often, float high, int octaves = 5, float3 moved = 0.0, uint number = 0u) {
        const Rise r = rises(number, often * own + moved, finest(often), octaves);
        const float3 slope = high * often * r.slope;
        SpreadNormal o = raised(Amount(high * r.value, float2(dot(slope, ownX), dot(slope, ownY))));
        // The surface's own space may be another size than the scene's.
        const float size = (dot(ownX, ownX) + dot(ownY, ownY)) / max(dot(positionX, positionX) + dot(positionY, positionY), 1e-30);
        o.spread = (2.0 / 3.0) * high * high * dot(often, often) * r.lost * size;
        return o;
    }
    // The normal where the surface is `height` metres higher, out of its front, than its mesh: the change from pixel to pixel tilts it.
    // (Mikkelsen, "Bump Mapping Unparametrized Surfaces on the GPU", 2010.)
    public SpreadNormal raised(Amount height) {
        const float3 a = cross(positionY, normal), b = cross(normal, positionX);
        const float size = dot(positionX, a);
        const float2 up = height.slope * (front ? 1.0 : -1.0) * (size < 0.0 ? -1.0 : 1.0);
        const float3 turned = abs(size) * normal - up.x * a - up.y * b;
        SpreadNormal o;
        o.direction = dot(turned, turned) > 0.0 ? turned : normal;
        o.spread = 0.0;
        return o;
    }

    // A picture upright over (u, v) from 0 to 1, v upwards, filtered to what the pixel covers. (`nonuniform`: one dispatch shades
    // surfaces whose textures differ.)
    public float4 sample(Tex2D texture, Sampler sampler) {
        return nonuniform(texture).SampleGrad(nonuniform(sampler), float2(uv.x, 1.0 - uv.y), float2(uvX.x, -uvX.y), float2(uvY.x, -uvY.y));
    }
    public float4 sample2(Tex2D texture, Sampler sampler) {
        return nonuniform(texture).SampleGrad(nonuniform(sampler), float2(uv2.x, 1.0 - uv2.y), float2(uv2X.x, -uv2X.y), float2(uv2Y.x, -uv2Y.y));
    }

    // The normal a normal map gives: `n` is its texel times 2 minus 1, x along rising u and y along rising v, upwards in the picture, `scale`
    // its strength. The map belongs to the front: from behind, what rises there sinks.
    public SpreadNormal tangentNormal(float3 n, float scale = 1.0) {
        const float side = front ? 1.0 : -1.0;
        const float3 t = tangent.xyz, b = cross(normal * side, t) * tangent.w;
        SpreadNormal o;
        const float3 turned = (t * n.x + b * n.y) * (scale * side) + normal * n.z;
        o.direction = dot(turned, turned) > 1e-12 ? turned : normal;
        // Normals that were averaged are shorter. Less than kRoundingOfMap is only the rounding of 8 bits.
        o.spread = saturate(2.0 * (1.0 - length(n)) - kRoundingOfMap) * scale * scale;
        return o;
    }
}
static const float kRoundingOfMap = 0.014;

// For the engine: whether code that has run gave an opacity. Code that never does leaves nothing of this behind, and so the build
// finds out which materials can let light through.
static bool gGaveOpacity = false;
void giveOpacity() {
    __target_switch {
    case cpp: break;  // a function called from outside has no such variable on a processor
    default: gGaveOpacity = true;
    }
}
public bool gaveOpacity() { return gGaveOpacity; }

// How a surface scatters light and what it emits. Made by metalRough and changed by the functions of its own, whose
// arguments are held to what each can mean; what it holds is the engine's.
public struct Material {
    internal float3 base;
    internal float metal, roughness;
    internal float3 radiance;
    internal SpreadNormal bent;
    internal bool bends;
    internal float open;
    internal bool alone;
    internal float share;

    // Light of its own, in cd/m2.
    [mutating] internal void emit(float3 light) { radiance = light; }
    public Material emitting(float3 light) {
        Material m = this;
        m.emit(light);
        return m;
    }
    // Another normal than the point's; one without a direction leaves the point's.
    public Material withNormal(SpreadNormal n) {
        const float size = dot(n.direction, n.direction);
        Material m = this;
        m.bent = n;
        m.bends = size > 1e-30 && size < 1e30;  // and so not for what is no number
        return m;
    }
    public Material withNormal(float3 direction, float spread = 0.0) {
        SpreadNormal n;
        n.direction = direction;
        n.spread = spread;
        return withNormal(n);
    }
    // The share of the light from all sides (the sky, the fill) that arrives, where the mesh does not show what holds it
    // back: a texture's occlusion. No lamp is darkened by it, nor light that is followed from surface to surface.
    public Material occluded(float share) {
        Material m = this;
        m.open = saturate(share);
        return m;
    }

    // How much of what lies behind it covers: 1 all of it, unless this says otherwise, and 0 is not there at all. A leaf's
    // outline, a stroke's dry end.
    public Material withOpacity(float share) {
        Material m = this;
        m.share = saturate(share);
        giveOpacity();
        return m;
    }

    // This light of its own, in cd/m2, and nothing that lamps, the sky or a fill would add: a screen, a sign, a filament.
    public static Material lightOnly(float3 light) {
        Material m = metalRough(0.0, 0.0, 1.0);
        m.radiance = light;
        m.alone = true;
        return m;
    }

    // For the engine: with what a body sends inside, where it is cut open, on top.
    public Material shiningBy(float3 more) {
        Material m = this;
        m.radiance += more;
        return m;
    }
    // For the engine: the 16 bytes a surface's material is handed on in, as light: turned to its primaries, and only then held
    // to what each can be; `exposure` times its radiance.
    public uint4 packed(float exposure) {
        const float3 light = toLight(radiance) * exposure;
        return alone ? packedLight(light, share) : packedLit(toLight(base), metal, roughness, open, light, bends, bent, share);
    }
}

// A metal (1) or not (0), rough (1) or polished (0). `base` is the colour of what it sends back.
public Material metalRough(float3 base, float metal, float roughness) {
    Material m;
    m.base = base;
    m.metal = saturate(metal);
    m.roughness = saturate(roughness);
    m.radiance = 0.0;
    m.bent.direction = float3(0.0, 0.0, 1.0);
    m.bent.spread = 0.0;
    m.bends = false;
    m.open = 1.0;
    m.alone = false;
    m.share = 1.0;
    return m;
}

// `reads` is of kReads*.
public interface ISurfaceMaterial {
    associatedtype Params;
    static const uint reads;
    static Material eval(Params p, MaterialPoint at);
}

// ---- A surface that answers the light with colours of its own -------------------------------------------------------

// A number and its change to the next pixel to the right and below. A step over a plain number has stairs for an edge; over
// this one step() makes it a pixel soft.
public struct Amount {
    public float value;
    public float2 slope;

    public __init() {
        value = 0.0;
        slope = 0.0;
    }
    public __init(float value, float2 slope = 0.0) {
        this.value = value;
        this.slope = slope;
    }
    // The most it changes from a pixel to the next.
    public property float change { get { return length(slope); } }
    // Held between two numbers, where it no longer changes.
    public Amount held(float low, float high) {
        return value < low ? Amount(low) : value > high ? Amount(high) : this;
    }
    // To a power, for a number from 0 up.
    public Amount power(float e) {
        const float v = max(value, 0.0);
        return Amount(pow(v, e), v > 0.0 ? slope * (e * pow(v, e - 1.0)) : 0.0);
    }
}
public Amount operator+(Amount a, Amount b) { return Amount(a.value + b.value, a.slope + b.slope); }
public Amount operator+(Amount a, float b) { return Amount(a.value + b, a.slope); }
public Amount operator+(float a, Amount b) { return b + a; }
public Amount operator-(Amount a, Amount b) { return Amount(a.value - b.value, a.slope - b.slope); }
public Amount operator-(Amount a, float b) { return Amount(a.value - b, a.slope); }
public Amount operator-(float a, Amount b) { return Amount(a - b.value, -b.slope); }
public Amount operator*(Amount a, Amount b) { return Amount(a.value * b.value, a.slope * b.value + b.slope * a.value); }
public Amount operator*(Amount a, float b) { return Amount(a.value * b, a.slope * b); }
public Amount operator*(float a, Amount b) { return b * a; }

// 0 below `edge` and 1 above, going over within `width` of the amount's own, and never within less than a pixel of the picture.
public float step(Amount a, float edge, float width) {
    const float half = 0.5 * max(width, a.change);
    return half > 0.0 ? smoothstep(edge - half, edge + half, a.value) : float(a.value >= edge);
}

// How much of one lamp arrives at a point.
public struct ArrivingLamp {
    public Amount arrives;  // 0 to 1: the shadow alone, over the lamp's width and the pixel
    public Amount facing;   // the angle alone: 1 for a surface square to it, 0 along it, below 0 on the side turned away
    public float3 light;    // what a white matte surface square to it sends, all of it arriving
    public float3 toLamp;   // unit, in the scene

    // Both together, as light falls: 0 to 1.
    public property Amount lit { get { return arrives * facing.held(0.0, 1.0); } }
}
public static const uint kMostLamps = 4u;

// What arrives at a point of a surface. Every light is linear and in cd/m2, whatever the camera's exposure, in the sRGB
// primaries as every colour here. Light can be more saturated than those hold, a red lamp's on red say: a part of it is then
// a little below 0. So take a power or a root of max(light, 0.0), and let a step() go by an Amount: those are made of the
// light itself and are never below 0.
public struct Arriving {
    public ArrivingLamp lamps[kMostLamps];  // those that the scene names (`lamps=[sun]`), in that order
    public Amount together;   // of all lamps, named or not, their shadows and angles in it: 1 is what the strongest alone gives a
                              // surface square to it, so where several lamps meet it can be more
    public Amount open;       // 0 to 1: how much of what is all round, sky and fill, is not hidden
    public float3 around;     // what a white matte surface sends of the sky and the fill
    public float3 rest;       // and of all lamps that are not named, their shadows and angles in it
    public float3 highlight;  // what the surface mirrors of all lamps, by its own metal and roughness
    public float3 unshaded;   // `rest` as if nothing stood between and each lamp shone on the surface square: a colour of light that
                              // no shadow's edge changes
    public Amount shine;      // how bright `highlight` is, for a step(): 1 is as bright as a white matte surface square to the strongest lamp,
                              // and what is polished goes far above
}

// Five colours by how light a place is, each going over into the next at one of `edges`, within `width` (step()). They are mixed
// as paint and screens mix, by their sRGB codes. shown(tones(...)) of one Amount that says it all, such as
// 0.2 + 0.8 * lamp.lit - 0.3 * (1.0 - light.open), is a painting's light and shade.
public float3 tones(Amount a, float3 deepest, float3 shade, float3 middle, float3 light, float3 brightest, float4 edges, float width) {
    float3 c = encoded(deepest);
    c = lerp(c, encoded(shade), step(a, edges.x, width));
    c = lerp(c, encoded(middle), step(a, edges.y, width));
    c = lerp(c, encoded(light), step(a, edges.z, width));
    c = lerp(c, encoded(brightest), step(a, edges.w, width));
    return linear(c);
}

// What a painted surface answers with: shown(colour), or for a thing that is to glow in the scene's light asLight(amount).
public struct Answer {
    internal float3 colour;
    internal bool light;
    internal float share;

    // How much of what lies behind it covers, as Material.withOpacity.
    public Answer withOpacity(float share) {
        Answer a = this;
        a.share = saturate(share);
        giveOpacity();
        return a;
    }

    // For the engine: the 16 bytes that it is handed on in.
    public uint4 packed(float exposure) {
        return light ? packedLight(toLight(colour) * exposure, share) : packedShown(colour, share);
    }
}
// A linear colour as the picture is to show it: no look and no exposure changes it, as they change none of a drawing. Brighter
// than white it blooms.
public Answer shown(float3 colour) {
    Answer a;
    a.colour = colour;
    a.light = false;
    a.share = 1.0;
    return a;
}
// Light of the scene's, in cd/m2, which the exposure and the look make a colour of, as of all light.
public Answer asLight(float3 amount) {
    Answer a;
    a.colour = amount;
    a.light = true;
    a.share = 1.0;
    return a;
}

// For the engine: an answer that is the one for a share 1 - w of the shutter, and for the rest the other. Of a drawing's colour and of
// light there is no middle: the longer one stands.
public Answer mixedAnswers(Answer a, Answer b, float w) {
    const bool later = w > 0.5;
    if (a.light != b.light) {
        Answer o = a;
        if (later) o = b;
        o.share = lerp(a.share, b.share, w);
        return o;
    }
    const float2 covers = float2((1.0 - w) * a.share, w * b.share);
    const float all = covers.x + covers.y;
    a.colour = all > 0.0 ? (covers.x * a.colour + covers.y * b.colour) / all : a.colour;
    a.share = all;
    return a;
}

// What light a surface sends back straight on, unscattered (light/lamps.slang's mirroredStraight).
static const float kMirrored = 0.04;
float3 mirroredOf(float3 base, float metal) { return kMirrored * (1.0 - metal) + base * metal; }
// For the engine: the mean of what a surface is at several places of a pixel, as one record. What it scatters and what it mirrors are the
// means of theirs. Its highlight is as wide as theirs together, and wider by how far the authors' normals lie apart: what is finer than
// a pixel is a rougher surface. Of a drawing's colour and of light there is no middle: that of which there is more stands, for all.
public struct RecordsMean {
    float3 scattered, mirrored, light, shown, normal;
    float3 more;  // the square of the highlight's width, `open`, 1 - metal
    float all, drawn, lit, bent;
    public __init() { scattered = mirrored = light = shown = normal = 0.0, more = 0.0, all = drawn = lit = bent = 0.0; }
    [mutating] public void add(MaterialRecord r) {
        all += 1.0;
        if (r.shown) {
            shown += r.emitted, drawn += 1.0;
            return;
        }
        light += r.emitted;
        if (r.alone) return;
        const float width = max(r.roughness * r.roughness, 0.002);
        scattered += r.base * (1.0 - r.metal), mirrored += mirroredOf(r.base, r.metal);
        if (r.bent) normal += r.normal, bent += 1.0;
        more += float3(min(width * width + r.spread, 1.0), r.open, 1.0 - r.metal), lit += 1.0;
    }
    public uint4 packed() {
        if (2.0 * drawn > all) return packedShown(shown / drawn, 1.0);
        const float of = max(all - drawn, 1.0);
        const float3 own = light / of;
        if (lit == 0.0) return packedLight(own, 1.0);
        // The base and the metal that send back as much of both. Of the two there may be, the one like theirs.
        const float3 s = scattered / of, f = mirrored / of, eye = float3(0.2126, 0.7152, 0.0722);
        const float part = dot(s, eye), both = part + dot(f, eye), root = sqrt(max(both * both - 4.0 * kMirrored * part, 0.0));
        const float theirs = more.z / lit, other = (both + root) / (2.0 * kMirrored);
        float dull = saturate(2.0 * part / max(both + root, 1e-6));
        if (other <= 1.0 && abs(other - theirs) < abs(dull - theirs)) dull = other;
        SpreadNormal n;
        n.direction = normal, n.spread = 0.0;
        const float size = length(normal) / max(bent, 1.0);
        const bool bends = 2.0 * bent >= lit && size > 1e-3;
        const float width = more.x / lit + (bends ? 2.0 * saturate(1.0 - size) : 0.0);
        return packedLit(max(s + f - kMirrored * dull, 0.0), 1.0 - dull, sqrt(sqrt(min(width, 1.0))), more.y / lit, own, bends, n, 1.0);
    }
}

// For the engine: an answer as an eye takes it, near enough to compare two; 1/255 is a code. `light` is as exposed, and is brought within
// what a picture shows.
public float4 seenAnswer(float3 colour, bool light, float share) {
    const float3 c = max(colour, 0.0), shown = light ? c / (1.0 + max(c.x, max(c.y, c.z))) : min(c, 1.0);
    return float4(sqrt(shown) * share, share);
}
public float4 seenAnswer(Answer a, float exposure) { return seenAnswer(a.light ? a.colour * exposure : a.colour, a.light, a.share); }
// And a surface that lamps light, as far as its look can be told before they have: in a light from one side, which a normal of the
// author's meets otherwise, and in some from all round, as open as it is; its highlight is as wide as the spread of such normals makes it.
// `light`: its own, as exposed.
float4 seenSurface(float3 base, float metal, float roughness, float open, bool bent, float3 normal, float spread, float3 light) {
    const float2 way = bent ? float2(dot(normal, float3(0.36, 0.48, 0.8)), dot(normal, float3(0.8, -0.6, 0.0))) * 0.5 + 0.5 : 0.5;
    const float3 own = max(light, 0.0), sent = (base * (1.0 - metal) + mirroredOf(base, metal)) * (0.35 * open + 0.65 * way.x);
    const float width = roughness * roughness, dull = bent && spread > 0.0 ? sqrt(sqrt(min(width * width + spread, 1.0))) : roughness;
    return float4(sqrt(saturate(sent + own / (1.0 + max(own.x, max(own.y, own.z))))), 0.4 * dull + 0.3 * metal + 0.3 * way.y);
}
public float4 seenAnswer(Material m, float exposure) {
    const float3 light = toLight(m.radiance) * exposure;
    if (m.alone) return seenAnswer(light, true, m.share);
    return seenSurface(saturate(toLight(m.base)), m.metal, m.roughness, m.open, m.bends, m.bends ? normalize(m.bent.direction) : float3(0.0), m.bent.spread, light);
}
public float4 seenAnswer(MaterialRecord r) {
    return r.alone ? seenAnswer(r.emitted, !r.shown, r.opacity) : seenSurface(r.base, r.metal, r.roughness, r.open, r.bent, r.normal, r.spread, r.emitted);
}
public float answersApart(float4 seen, float4 other) {
    const float4 off = abs(seen - other);
    return max(max(off.x, off.y), max(off.z, off.w));
}
public bool answersPart(float4 seen, float4 other) { return answersApart(seen, other) > 8.0 / 255.0; }

// A surface that is painted: what it shows follows from how much light arrives there, by a rule of the author's. A shade with a
// colour of its own, a shadow with a drawn edge. Nothing is added to the answer, and glass, air, bloom and focus lie over it as
// over anything else. `reads` is of kReads*; `lamps` is how many the scene names, 0 to 4. In a blurred frame it is asked once, for
// the middle of the shutter.
public interface IPaintedSurface {
    associatedtype Params;
    static const uint reads;
    static const uint lamps;
    static Answer eval(Params p, MaterialPoint at, Arriving light);
}

// A painted surface whose light is told at a place that it says: the middle of a brush mark, of a tile, of a leaf. Every pixel that
// says one place is told the same light, that of the place and not the pixel's own. So a mark has one tone from edge to edge,
// holds still from frame to frame, and changes as a whole as the sun goes round:
//
//     struct Strokes : ILitAtPlace {
//         struct Params { float size; [Color] float3 shade, light; }
//         static const uint reads = 0, lamps = 1;
//         static LightPlace place(Params p, PlacePoint at) {
//             const float3 middle = (floor(at.own / p.size) + 0.5) * p.size;
//             return { ontoSurface(at, middle, 0.01), at.normal, 0.02 };  // on the surface, or it is in its own shadow
//         }
//         static Answer eval(Params p, MaterialPoint at, Arriving light) {
//             return shown(lerp(p.shade, p.light, light.lamps[0].lit.value));
//         }
//     }
//
// `eval` runs at each pixel as ever, and its Arriving is the place's but for `open` and `around`, which stay the pixel's; no amount of
// a place has a slope. `place` is told nothing that hangs on who looks: a mark that did would swim.
public interface ILitAtPlace : IPaintedSurface {
    static LightPlace place(Params p, PlacePoint at);
}
public struct PlacePoint {
    public float3 own, normal;  // in the surface's own space, the normal unit and of its front
    public float2 uv, uv2;      // kReadsUv, kReadsUv2
    public float4 color;        // kReadsColor
    public float value;         // kReadsValue
}
public struct LightPlace {
    public float3 own, normal;  // likewise; the normal of any length. Seen from behind, the engine turns it over
    public float clear;         // metres along the normal, 0 or more: what stands nearer throws no shadow on it, the surface itself most of all
}

// A mark's middle, which mostly lies beside the surface, moved along the normal onto it. Every pixel works that out from its own
// point, and all of a mark have to say one place to the last bits or so, or each is a place of its own, with its own light and at the
// cost of its own rays: so the way is held to steps of `step`, a tenth of a mark say, in the surface's own space. The normal, too, has
// to be the mark's and not the pixel's: on what is round, one that follows from `middle`.
public float3 ontoSurface(PlacePoint at, float3 middle, float step) {
    const float3 out = normalize(at.normal);
    return middle + out * (rint(dot(at.own - middle, out) / step) * step);
}

// ---- What a body is made of, inside ---------------------------------------------------------------------------------

// What a solid is made of below its skin, place by place: the rings of a log, the layers of the ground, rust that eats its way in
// from the rim. Everything that gets below the skin asks the one function: a cut face, a surface that was carved out of it, and
// with a way the light that goes through it.
//
//     struct Rust : IMatter {
//         struct Params { [Color] float3 iron, rust; float deep; }
//         static Matter at(Params p, InsidePoint at, uint seed) {
//             const float edge = p.deep * (0.6 + 0.8 * noise(seed, 20.0 * at.place, 20.0 * at.width, 4));
//             return Matter(lerp(p.rust, p.iron, smoothstep(0.8 * edge, 1.2 * edge, at.depth)));
//         }
//     };
//
// A place asked for is one of the body at rest, before it was moved, bent or grew: so layers bend with a body that bends. What
// moves through a body goes by at.seconds, or by a value of Params that moves.
public struct InsidePoint {
    public float3 place;   // in the body's own space at rest, in metres: of a solid from its middle, along its own axes
    public float width;    // how wide what is asked for is there, a pixel or a step on the way, in metres: detail finer than that should
                           // fade, as noise(seed, k * at.place, k * at.width, octaves) does. 0 where the exact line is asked for
    public float seconds;  // the body's time, which is the film's for one that has none of its own
    public float depth;    // how far below its skin, in metres at rest; 0 on it. Worked out only for a type that reads it
}

// What it is made of there. What a type never says stays as it is stated for the whole body: a type that says a colour alone is
// opaque, unless the body states a way.
public struct Matter {
    internal float3 ofColor, ofWay, ofLight;
    // Which of them the type says: apart, so that the build finds out which it can say at all.
    internal bool colorSaid, waySaid, lightSaid;

    // What a thick piece of it sends back of even light, by channel, 0 to 1. It alone says how much of the light goes on at each
    // meeting: 0 is glass, which only swallows, and near 1 is milk.
    public property float3 color {
        get { return ofColor; }
        set { ofColor = newValue; colorSaid = true; }
    }
    // How far light goes in it before it meets something, by channel, in metres of the body at rest: 0 is opaque, and there is no end
    // to it where there is nothing, as in 1.0 / density.
    public property float3 way {
        get { return ofWay; }
        set { ofWay = newValue; waySaid = true; }
    }
    // Light that it sends itself: of what is opaque in cd/m2 from its face, of what has a way so much from each metre of it.
    public property float3 light {
        get { return ofLight; }
        set { ofLight = newValue; lightSaid = true; }
    }

    public __init() {
        ofColor = ofWay = ofLight = 0.0;
        colorSaid = waySaid = lightSaid = false;
    }
    public __init(float3 color) {
        ofColor = color, ofWay = ofLight = 0.0;
        colorSaid = true, waySaid = lightSaid = false;
    }
    public __init(float3 color, float3 way) {
        ofColor = color, ofWay = way, ofLight = 0.0;
        colorSaid = waySaid = true, lightSaid = false;
    }
    public __init(float3 color, float3 way, float3 light) {
        ofColor = color, ofWay = way, ofLight = light;
        colorSaid = waySaid = lightSaid = true;
    }

    // For the engine: with what is stated for the whole body where the type says nothing, and all of it held to what it can be.
    public Matter over(float3 color, float3 way, float3 light) {
        return Matter(saturate(colorSaid ? ofColor : color), min(waySaid ? ofWay : way, kNoEnd), lightSaid ? ofLight : max(light, 0.0));
    }
    public property bool saysWay { get { return waySaid; } }
    // For the build, which asks what a body sends: its colour in thirty bits, one that says whether it says any and one of its light, and
    // that light.
    public uint4 told() {
        const uint3 c = uint3(sqrt(saturate(toLight(ofColor))) * 1023.0 + 0.5);
        return uint4(c.r | c.g << 10 | c.b << 20 | (colorSaid ? 1u << 30 : 0u) | (lightSaid ? 1u << 31 : 0u), asuint(max(toLight(ofLight), 0.0)));
    }
}
static const float kNoEnd = 1e30;

public interface IMatter {
    associatedtype Params;
    static Matter at(Params p, InsidePoint at, uint seed);
}

// ---- For the engine: a packed material read again ------------------------------------------------------------------

// The first word's two top bits; the last word's top bit is set where an opacity below 1 follows, in place of a normal's last
// bits, or of the normal where the point's own is kept. A record of light alone has it in the first word.
static const uint kBends = 1u, kAlone = 2u, kShown = 3u;
static const float kHalfFine = 16382.0, kHalfCoarse = 4094.0;  // even counts of steps, so that an axis is exact
// A record of light alone, pre-exposed: the shared exponent of the others has too few steps for a dark part beside a bright one.
uint4 packedAlone(uint kind, float3 v, float share) {
    const float3 held = clamp(v, 0.0, 65504.0);
    uint first = kind << 30;
    if (share < 1.0) first |= 1u << 29 | uint(share * 65535.0 + 0.5);
    return uint4(first, asuint(held.r), asuint(held.g), asuint(held.b));
}
uint4 packedLit(float3 base, float metal, float roughness, float open, float3 light, bool bends, SpreadNormal bent, float share) {
    const uint3 b = uint3(sqrt(saturate(base)) * 1023.0 + 0.5);
    const uint4 u = uint4(float4(metal, roughness, bends ? sqrt(saturate(bent.spread)) : 0.0, open) * 255.0 + 0.5);
    const uint flags = bends ? kBends : 0u;
    uint last = bends ? octahedral(bent.direction, kHalfFine) : 0u;
    if (share < 1.0) last = 1u << 31 | (bends ? octahedral(bent.direction, kHalfCoarse) | uint(share * 127.0 + 0.5) << 24 : uint(share * 65535.0 + 0.5));
    return uint4(b.x | b.y << 10 | b.z << 20 | flags << 30, u.x | u.y << 8 | u.z << 16 | u.w << 24, sharedExponent(max(light, 0.0)), last);
}
uint4 packedLight(float3 light, float share) { return packedAlone(kAlone, light, share); }
// And of a display-linear colour that no look touches.
uint4 packedShown(float3 colour, float share) { return packedAlone(kShown, colour, share); }
// Of a pixel that shows two materials of one surface, or light of its own beside another's: where the record of the first lies among
// the view's others, the second's after it, and how many sixteenths of what the surface covers there are the second's.
public uint4 packedPair(uint at, uint second) { return uint4(kAlone << 30 | 1u << 28 | second, at, 0u, 0u); }
public bool isPair(uint4 record) { return record.x >> 28 == (kAlone << 2 | 1u); }
public struct MaterialRecord {
    public float3 base;
    public float metal, roughness;
    public float3 emitted;  // radiance, pre-exposed
    public float3 normal;   // unit, in the scene, on whichever side the author left it; the point's own where it is kept
    public bool bent;       // the author's
    public float spread;
    public float open;
    public bool alone;      // `emitted` is all the light that the surface sends,
    public bool shown;      // or, display-linear, all that it shows
    public float opacity;   // of all of it
}
public MaterialRecord unpackMaterial(uint4 w, float3 normal) {
    MaterialRecord o;
    o.alone = w.x >> 31 != 0u;
    o.shown = w.x >> 30 == kShown;
    if (o.alone) {
        o.base = 0.0;
        o.metal = 0.0;
        o.roughness = 1.0;
        o.spread = 0.0;
        o.open = 1.0;
        o.bent = false;
        o.normal = normal;
        o.emitted = asfloat(w.yzw);
        o.opacity = (w.x >> 29 & 1u) != 0u ? float(w.x & 0xffffu) / 65535.0 : 1.0;
        return o;
    }
    const float3 b = float3(uint3(w.x, w.x >> 10, w.x >> 20) & 1023u) / 1023.0;
    const float4 u = float4(uint4(w.y, w.y >> 8, w.y >> 16, w.y >> 24) & 255u) / 255.0;
    o.base = b * b;
    o.metal = u.x;
    o.roughness = u.y;
    o.spread = u.z * u.z;
    o.open = u.w;
    o.emitted = fromSharedExponent(w.z);
    o.bent = (w.x >> 30 & kBends) != 0u;
    const bool through = w.w >> 31 != 0u;
    o.opacity = !through ? 1.0 : o.bent ? float(w.w >> 24 & 127u) / 127.0 : float(w.w & 0xffffu) / 65535.0;
    o.normal = !o.bent ? normal : through ? fromOctahedral(w.w & 0xffffffu, 12u, kHalfCoarse) : fromOctahedral(w.w & 0xfffffffu, 14u, kHalfFine);
    return o;
}

// Exact, as no backend's exp2 has to be.
float powerOfTwo(int e) { return asfloat(uint(e + 127) << 23); }
// Nine bits for each colour and five for their exponent, as the shared-exponent texture format has them.
public uint sharedExponent(float3 c) {
    c = min(c, 65408.0);
    const float top = max(max(c.r, c.g), c.b);
    int e = top > 0.0 ? max(int(asuint(top) >> 23) - 127, -16) + 1 : -15;
    if (uint(top * powerOfTwo(9 - e) + 0.5) == 512u) ++e;
    const uint3 m = uint3(c * powerOfTwo(9 - e) + 0.5);
    return m.x | m.y << 9 | m.z << 18 | uint(e + 15) << 27;
}
public float3 fromSharedExponent(uint w) {
    return float3(uint3(w, w >> 9, w >> 18) & 511u) * powerOfTwo(int(w >> 27) - 24);
}
uint octahedral(float3 n, float steps) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    const float2 side = select(n.xy >= 0.0, float2(1.0), float2(-1.0));
    const float2 p = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * side;
    const uint2 q = uint2(saturate(p * 0.5 + 0.5) * steps + 0.5);
    return q.x | q.y << (steps == kHalfFine ? 14 : 12);
}
float3 fromOctahedral(uint w, uint bits, float steps) {
    const float2 p = float2(uint2(w, w >> bits) & ((1u << bits) - 1u)) / (0.5 * steps) - 1.0;
    float3 n = float3(p, 1.0 - abs(p.x) - abs(p.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * select(n.xy >= 0.0, float2(1.0), float2(-1.0));
    return normalize(n);
}
