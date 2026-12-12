// N3's test package kernels' authored types (not a kernel module): the extension points' types, each written once and
// the pointwise ones used by both their forms (pkg_effect.slang and pkg_grain.slang, separate; effect_encode.slang and
// grain_encode.slang, specialised). None rounds to its form: the wrapper does (package.slang).
module pkgtypes;
import palladion.graph.package;
import testops;

// Stage 1: an integer field, 24 bits of a hash of the texel, its salt and the seed (exact in R32Uint, and as a float).
public struct HashTexelParams {
    public uint salt;
    public uint mask;
}
public struct HashTexel : IDataTexel {
    public typealias Params = HashTexelParams;
    public typealias Texel = uint;
    public static uint eval(HashTexelParams p, uint2 xy, uint2 extent, uint seed) {
        return gMix(xy.x, xy.y, p.salt, seed ^ (extent.x << 16)) & p.mask;
    }
}

// Stage 1, a float field in a binary16 product: four 24-bit fractions of a hash of the texel, its salt and the seed,
// returned unrounded (almost none is a binary16 value), so the product's bytes show the wrapper's rounding: roundHalf,
// where the device's own store would round toward zero.
public struct FieldTexel : IDataTexel {
    public typealias Params = HashTexelParams;
    public typealias Texel = float4;
    public static float4 eval(HashTexelParams p, uint2 xy, uint2 extent, uint seed) {
        return float4(gUnit(gMix(xy.x, xy.y, p.salt, seed)), gUnit(gMix(xy.x, xy.y, p.salt + 1u, seed)),
                      gUnit(gMix(xy.x, xy.y, p.salt + 2u, seed)), gUnit(gMix(xy.x, xy.y, p.salt + 3u, seed)));
    }
}

// Stage 6, pointwise: a gain and a bias, a product feeding a sum (contraction would change it).
public struct TintParams {
    public float4 gain;
    public float4 bias;
}
public struct Tint : IFrameEffect {
    public typealias Params = TintParams;
    public static float4 eval(TintParams p, float2 pos, float4 colour, uint seed) { return colour * p.gain + p.bias; }
}

// Stage 6, pointwise and stochastic: grain, a hash of the pixel and the seed (its only variation) scaled by `amount`
// around zero and added to the colour, in an 8-bit product.
public struct GrainParams {
    public float4 amount;
}
public struct Grain : IFrameEffect {
    public typealias Params = GrainParams;
    public static float4 eval(GrainParams p, float2 pos, float4 colour, uint seed) {
        const uint2 xy = uint2(pos);  // the pixel centre's integer part: the pixel
        const float4 n = float4(gUnit(gMix(xy.x, xy.y, seed, 0u)), gUnit(gMix(xy.x, xy.y, seed, 1u)),
                                gUnit(gMix(xy.x, xy.y, seed, 2u)), gUnit(gMix(xy.x, xy.y, seed, 3u)));
        return colour + (n - 0.5) * p.amount;
    }
}

// Stage 6, a filter with reach: the largest value of each component over a square of the declared radius (exact, so
// the CPU computes the same bytes).
public struct MaxFilterParams {
    public int radius;
    public uint pad;
}
public struct MaxFilter : IFrameFilter {
    public typealias Params = MaxFilterParams;
    public static float4 eval(MaxFilterParams p, float2 pos, FrameIn frame, uint seed) {
        float4 m = frame.load(int2(0));
        for (int dy = -p.radius; dy <= p.radius; ++dy)
            for (int dx = -p.radius; dx <= p.radius; ++dx) m = max(m, frame.load(int2(dx, dy)));
        return m;
    }
}
