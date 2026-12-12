// N3's test package kernels' authored types (not a kernel module): one type per extension point, written once and used
// by both forms of the pointwise one (pkg_effect.slang, separate; effect_encode.slang, specialised).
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

// Stage 6, pointwise: a gain and a bias, a product feeding a sum (contraction would change it).
public struct TintParams {
    public float4 gain;
    public float4 bias;
}
public struct Tint : IFrameEffect {
    public typealias Params = TintParams;
    public static float4 eval(TintParams p, float2 pos, float4 colour) { return colour * p.gain + p.bias; }
}

// Stage 6, a filter with reach: the largest value of each component over a square of the declared radius (exact, so
// the CPU computes the same bytes).
public struct MaxFilterParams {
    public int radius;
    public uint pad;
}
public struct MaxFilter : IFrameFilter {
    public typealias Params = MaxFilterParams;
    public static float4 eval(MaxFilterParams p, float2 pos, FrameIn frame) {
        float4 m = frame.load(int2(0));
        for (int dy = -p.radius; dy <= p.radius; ++dy)
            for (int dx = -p.radius; dx <= p.radius; ++dx) m = max(m, frame.load(int2(dx, dy)));
        return m;
    }
}
