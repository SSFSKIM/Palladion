// The encode compiled over a frame effect's type (not a kernel module: imported by effect_encode.slang and
// grain_encode.slang): kinds.slang's csToBytes with E.eval called where the unfused chain loads the effect's product,
// that product's rounding (`Round`) applied, and the node's seed passed as the separate form's wrapper passes it (the
// specialised form of a pointwise package kernel, NX6 property 5).
module encodeover;
import palladion.graph.package;

public struct EffectEncodePush<P> {
    public uint* bytes;
    public uint width;
    public uint first;
    public uint count;
    public uint seed;  // the effect node's seed, as the separate form's PackagePush.seed
    public uint height;
    public uint pad0;
    public P params;
    public DescriptorHandle<Texture2D<float4>> input;
};

public void effectEncode<E : IFrameEffect, let Round : int>(uint i, EffectEncodePush<E.Params> p) {
    if (i >= p.count) return;
    const uint r = p.first + i;
    const uint2 xy = uint2(r % p.width, r / p.width);
    const float4 c = p.input.Load(int3(int2(xy), 0));
    const uint4 v = asuint(E.eval(p.params, framePoint(xy, uint2(p.width, p.height)), c, p.seed).rounded(Round));
    const uint o = i * 4u;
    p.bytes[o] = v.x;
    p.bytes[o + 1u] = v.y;
    p.bytes[o + 2u] = v.z;
    p.bytes[o + 3u] = v.w;
}
