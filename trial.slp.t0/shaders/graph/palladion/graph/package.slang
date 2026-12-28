// Package kernels, the engine's side (contract NX6, "Package kernels: the signature per extension point"): the pushed
// block and the wrappers round an author's type. The interfaces are palladion.shader's (shaders/package), all that an
// author imports. Imported as palladion.graph.package.
//
// 1. The author writes a type; the entry point is the engine's. The author's type implements the extension point's
//    interface. The engine's wrapper (dataTexelMain, frameEffectMain, frameFilterMain) is generic over it and
//    over the output form's rounding (`Round`, one of kRound*, fixed by the product's form when the kernel is built),
//    stores the result with that rounding, and is what a pipeline is made from; the author never names an output and
//    never rounds to the form (a data texel's Texel conforms to IFormTexel, by which the wrapper rounds it).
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
//    (a fused form, whose unfused oracle is the separate form). Both pass E.eval the same seed.
// 6. A stochastic kernel takes the wrapper's seed (every eval receives it: PackagePush.seed, the node's seed) and has no
//    other source of variation. The node's seed is the first four bytes of the node's hash, little-endian: the same in
//    the separate and the fused form, independent of the preset, mixing in nothing else (the design's B19, stated for
//    package kernels). A kernel of several passes (palladion.shader's IFramePasses, IDataPasses) is given its pass too.
// A package kernel may be `keep` only: the engine passes ids through it.
module package;

// A sibling import: shaders/graph is not on the shader tool's include path, so a module here imports its neighbours
// by their own names, and a kernel under shaders/graph imports this one as palladion.graph.package.
__exported import forms;
__exported import palladion.shader;  // the interfaces, which authors import alone

public static const uint kPushBytes = 128;
public static const uint kWrapperBytes = 48;
public static const uint kParamsBytes = 80;

// ---- The output form's rounding -----------------------------------------------------------------------------------

// The output form's rounding, chosen when the kernel is built (the product's form is fixed by the preset): the forms'
// functions (forms.slang), so a wrapper's store holds a value already exact in the form and the device's own
// conversion has nothing left to choose (a binary16 store rounds toward zero on every device graph-check has seen).
public static const int kRoundExact = 0;   // R32Float, RGBA32Float, and every integer format
public static const int kRoundHalf = 1;    // R16Float, RG16Float, RGBA16Float: roundHalf
public static const int kRoundUnorm8 = 2;  // R8Unorm, RG8Unorm, RGBA8Unorm: roundUnorm8 (the code, then its value)

// A texel type a wrapper can round to its output form. The float types round by `form`; an integer type is exact in
// every integer format and ignores it (an integer texel stored to a float form is a package's error, which N6's
// builder refuses with the rest of the declared format).
public interface IFormTexel {
    This rounded(int form);
}
public extension float : IFormTexel {
    public float rounded(int form) {
        return form == kRoundHalf ? roundHalf(this) : form == kRoundUnorm8 ? roundUnorm8(this) : roundExact(this);
    }
}
public extension float2 : IFormTexel {
    public float2 rounded(int form) { return float2(this.x.rounded(form), this.y.rounded(form)); }
}
public extension float4 : IFormTexel {
    public float4 rounded(int form) {
        return form == kRoundHalf ? roundHalf4(this) : form == kRoundUnorm8 ? roundUnorm84(this) : roundExact4(this);
    }
}
public extension uint : IFormTexel {
    public uint rounded(int form) { return this; }
}
public extension uint2 : IFormTexel {
    public uint2 rounded(int form) { return this; }
}
public extension uint4 : IFormTexel {
    public uint4 rounded(int form) { return this; }
}
public float4 roundForm<let Round : int>(float4 v) { return v.rounded(Round); }

// ---- The wrapper's pushed block ---------------------------------------------------------------------------------

// The wrapper's 48 bytes around the author's Params: plain fields first, then Params, then the wrapper's handles
// (every handle after every plain field it follows, as the shader tool requires).
public struct PackagePush<P, Out : ITexelElement> {
    public uint2 origin;  // the region this dispatch covers, in the product's texels
    public uint2 extent;  // its extent
    public uint2 size;    // the product's whole extent
    public uint seed;     // the node's seed, from its hash (every eval receives it; a stochastic kernel's only variation)
    public uint reach;    // the declared reach (a frame filter), in pixels
    public P params;      // the author's, at most kParamsBytes
    public DescriptorHandle<RWTexture2D<Out>> output;
    public Tex2D input;   // the frame (effect, filter); unused by a data texel
}

// ---- The wrappers -----------------------------------------------------------------------------------------------

// Each stores its author's result rounded to the output form (`Round`, kRound*), and passes every eval the node's seed.

public void dataTexelMain<K : IDataTexel, let Round : int>(uint2 t, PackagePush<K.Params, K.Texel> p)
    where K.Texel : IFormTexel {
    if (any(t >= p.extent)) return;
    const uint2 xy = p.origin + t;
    p.output[xy] = K.eval(p.params, xy, p.size, p.seed).rounded(Round);
}

// The frame's height in its units: that of N3's test scenes. N6's builder writes a scene's own into the kernel's block.
static const float kFrameHeight = 8.0;
public FramePoint framePoint(uint2 xy, uint2 size) { return FramePoint(int2(xy), int2(size), kFrameHeight); }

public void frameEffectMain<E : IFrameEffect, let Round : int>(uint2 t, PackagePush<E.Params, float4> p) {
    if (any(t >= p.extent)) return;
    const uint2 xy = p.origin + t;
    const float4 c = p.input.Load(int3(int2(xy), 0));
    p.output[xy] = E.eval(p.params, framePoint(xy, p.size), c, p.seed).rounded(Round);
}

public void frameFilterMain<F : IFrameFilter, let Round : int>(uint2 t, PackagePush<F.Params, float4> p) {
    if (any(t >= p.extent)) return;
    const uint2 xy = p.origin + t;
    const FrameIn f = FrameIn(p.input, int2(xy), int2(p.size), int(p.reach));
    p.output[xy] = F.eval(p.params, framePoint(xy, p.size), f, p.seed).rounded(Round);
}
