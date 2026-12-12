// Package kernels: the signature per extension point (C12 N3, contract NX6, "Package kernels: the signature per
// extension point"), in Slang, for N6's builder, C2, C4 and C5. Imported as palladion.graph.package.
//
// 1. The author writes a type; the entry point is the engine's. The author's type implements the extension point's
//    interface below. The engine's wrapper (dataTexelMain, frameEffectMain, frameFilterMain) is generic over it, stores
//    the result with the output form's rounding, and is what a pipeline is made from; the author never names an output.
//    A package kernel's module declares its pushed block (PackagePush over its Params) and one entry calling the
//    wrapper; N6's builder generates those two declarations. One kernel per module (on Metal Slang gives every
//    entry point all of its module's pushed blocks).
// 2. `Params` is plain data and the engine's handle types, at most kParamsBytes (80): a draw or dispatch has one pushed
//    block of kPushBytes (128), of which the wrapper keeps kWrapperBytes (48): the region it covers (origin and extent,
//    so the lowering can split a product), the product's whole extent, a seed, the declared reach, the output's handle
//    and one input handle. Params holds scalars, vectors, matrices and Tex2D / Sampler handles (8 bytes each), no
//    pointer, and its handles come after all its other fields (the shader tool's rule for Metal's reflection). Its
//    layout is the same on both targets (the tool refuses one that is not). More values ride in a texture.
// 3. A texture is declared by being a field of Params; the scene binds it to a package resource (by a pin) or to
//    another node's output (an input port and a declared use). Its 8-byte handle is written by the wrapper's caller when
//    the pass is recorded, and is never hashed.
// 4. Identity and reach are ExprIR expressions over Params' scalar fields, carried with the kernel's resource; never
//    Slang (the daemon runs no Slang).
// 5. A pointwise point (the frame effect) has two forms with equal bits: separate, a Compute pass flagged
//    kPassNoAddress that writes a texture (frameEffectMain); and specialised, the engine's own pass compiled over the
//    author's type, calling E.eval where it would have loaded the kernel's product, with the product's rounding applied
//    (a fused form, whose unfused oracle is the separate form).
// 6. A stochastic kernel takes the wrapper's seed and has no other source of variation.
// A package kernel may be `keep` only: the engine passes ids through it.
module package;

// A sibling import: shaders/graph is not on the shader tool's include path, so a module here imports its neighbours
// by their own names, and a kernel under shaders/graph imports this one as palladion.graph.package.
__exported import forms;

public static const uint kPushBytes = 128;
public static const uint kWrapperBytes = 48;
public static const uint kParamsBytes = 80;

public typealias Tex2D = DescriptorHandle<Texture2D<float4>>;
public typealias Tex2DUint = DescriptorHandle<Texture2D<uint>>;

// ---- Extension points -----------------------------------------------------------------------------------------

// Stage 1, a data texel: one texel of a Data product in its declared format (`Texel`: float, float2, float4, uint, ...).
// Instance data is a data texel product read as a table: `count` records of `k` texels each, `count` a function of the
// parameters and never decided on the GPU.
public interface IDataTexel {
    associatedtype Params;
    associatedtype Texel : ITexelElement;
    static Texel eval(Params p, uint2 xy, uint2 extent, uint seed);
}

// Stage 6, a frame effect (pointwise): the pixel centre and its display-linear colour.
public interface IFrameEffect {
    associatedtype Params;
    static float4 eval(Params p, float2 pos, float4 colour);
}

// Stage 6, a frame filter: loads the frame within its declared reach.
public struct FrameIn {
    Tex2D frame;
    int2 centre;
    int2 last;    // extent - 1
    int reach;
    // The frame's display-linear colour at `offset` from the pixel, each component clamped to the declared reach and
    // the coordinate to the frame's edge: a filter reads nothing beyond what it declared.
    public float4 load(int2 offset) {
        const int2 d = clamp(offset, int2(-reach), int2(reach));
        return frame.Load(int3(clamp(centre + d, int2(0), last), 0));
    }
}
public interface IFrameFilter {
    associatedtype Params;
    static float4 eval(Params p, float2 pos, FrameIn frame);
}

// ---- The wrapper's pushed block ---------------------------------------------------------------------------------

// The wrapper's 48 bytes around the author's Params: plain fields first, then Params, then the wrapper's handles
// (every handle after every plain field it follows, as the shader tool requires).
public struct PackagePush<P, Out : ITexelElement> {
    public uint2 origin;  // the region this dispatch covers, in the product's texels
    public uint2 extent;  // its extent
    public uint2 size;    // the product's whole extent
    public uint seed;     // the node's seed (stochastic kernels)
    public uint reach;    // the declared reach (a frame filter), in pixels
    public P params;      // the author's, at most kParamsBytes
    public DescriptorHandle<RWTexture2D<Out>> output;
    public Tex2D input;   // the frame (effect, filter); unused by a data texel
}

// ---- The wrappers -----------------------------------------------------------------------------------------------

// A data texel's result is stored as it is: an integer format holds it exactly; a float one is rounded by the author's
// type to the product's form (forms.slang) when its form is not exact.
public void dataTexelMain<K : IDataTexel>(uint2 t, PackagePush<K.Params, K.Texel> p) {
    if (any(t >= p.extent)) return;
    const uint2 xy = p.origin + t;
    p.output[xy] = K.eval(p.params, xy, p.size, p.seed);
}

public void frameEffectMain<E : IFrameEffect, let Round : int>(uint2 t, PackagePush<E.Params, float4> p) {
    if (any(t >= p.extent)) return;
    const uint2 xy = p.origin + t;
    const float4 c = p.input.Load(int3(int2(xy), 0));
    p.output[xy] = roundForm<Round>(E.eval(p.params, float2(xy) + 0.5, c));
}

public void frameFilterMain<F : IFrameFilter, let Round : int>(uint2 t, PackagePush<F.Params, float4> p) {
    if (any(t >= p.extent)) return;
    const uint2 xy = p.origin + t;
    FrameIn f;
    f.frame = p.input;
    f.centre = int2(xy);
    f.last = int2(p.size) - 1;
    f.reach = int(p.reach);
    p.output[xy] = roundForm<Round>(F.eval(p.params, float2(xy) + 0.5, f));
}

// The output form's rounding, chosen when the kernel is built (the product's form is fixed by the preset).
public static const int kRoundExact = 0;
public static const int kRoundHalf = 1;
public static const int kRoundUnorm8 = 2;
public float4 roundForm<let Round : int>(float4 v) {
    if (Round == kRoundHalf) return roundHalf4(v);
    if (Round == kRoundUnorm8) return roundUnorm84(v);
    return roundExact4(v);
}
