// The forms' rounding functions (C12 N3, contract NX6, "Product types and forms"): what a kernel that writes a component
// of a form stores, and what a fused kernel that elides the component uses in its place. Shared by every fused kernel of
// the engine (N4's, N5's) and by N3's test kernels; imported as palladion.graph.forms.
//
// The rule they keep: rounding is the kernel's, never the store's. A kernel stores only values the component's format
// holds exactly, rounding with its form's function here, so the device's conversion on store is exact on every device,
// and a load gives the value back exactly. A fused kernel that elides the product applies the same function where the
// unfused chain would have stored and loaded (fusion's second condition), and so computes what the unfused chain reads.
// Whether a device's store and load are in fact exact for these values is what graph-check's fusion arm shows per
// executor (fused equals unfused, bit for bit).
//
// Every function is straight-line: no loop, no table, no index taken from data.
module forms;

// ---- binary16 (RGBA16Float, R16Float, RG16Float) ------------------------------------------------------------------

// A float as the binary16 value a half-float format holds: clamped to the largest finite half (65504), then converted by
// the device's cast and back (the cast of shaders/tier1/half16.slang: GLSL.std.450 PackHalf2x16 on SPIR-V, a conversion
// to half on Metal). The value returned is a half's exactly, so a store of it is exact; which rounding the cast uses is
// the device's, and what binds is that the same device gives the same bits every time, which a fused kernel that calls
// this same function inherits. A NaN is outside the contract (clamp is undefined on one in SPIR-V).
public float roundHalf(float x) {
    const float c = clamp(x, -65504.0, 65504.0);
    __target_switch {
    case spirv:
        const float2 v = float2(c, 0.0);
        const uint h = spirv_asm { result:$$uint = OpExtInst glsl450 PackHalf2x16 $v };
        return (spirv_asm { result:$$float2 = OpExtInst glsl450 UnpackHalf2x16 $h }).x;
    default:
        return f16tof32(f32tof16(c));
    }
}
public float4 roundHalf4(float4 v) { return float4(roundHalf(v.x), roundHalf(v.y), roundHalf(v.z), roundHalf(v.w)); }

// ---- 8-bit unsigned normalized (RGBA8Unorm, R8Unorm, RG8Unorm) -----------------------------------------------------

// The 8-bit code of a float: clamp to [0, 1], scale by 255, round to nearest with ties up. Two roundings (the scale and
// the half's add), each pinned by the module's contraction mark; the same code in every kernel that uses the form.
public uint unorm8Code(float x) {
    const float c = clamp(x, 0.0, 1.0);
    return min(uint(floor(c * 255.0 + 0.5)), 255u);
}

// The float a load of code k gives: k / 255 rounded to nearest even, built exactly from integers (division is not
// correctly rounded on every GPU, and a constant 1/255 times k is not k / 255). For 1 <= k <= 254 the exponent is
// -s with s = 8 - firstbithigh(k) (so 255 <= k * 2^s < 510), and the significand with its leading bit is
// k * 2^(s + 23) / 255 rounded to nearest: t = k * 2^s fits in 9 bits, t * 2^23 below 2^32, and the remainder r of
// the division by 255 rounds up when 2r > 255 (255 being odd, there is no tie). The result is what the formats' rule of
// conversion gives (Vulkan's and Metal's c / (2^8 - 1)) when the device rounds it correctly; whether it does is what
// the fusion arm shows.
public float unorm8Value(uint k) {
    if (k == 0u) return 0.0;
    if (k >= 255u) return 1.0;
    const uint s = 8u - uint(firstbithigh(k));
    const uint t = k << s;
    const uint n = t << 23;
    const uint q = n / 255u;
    const uint r = n - q * 255u;
    const uint m = q + (2u * r > 255u ? 1u : 0u);
    return asfloat(((127u - s) << 23) | (m - (1u << 23)));
}

// A float as the value an 8-bit unsigned normalized format holds and loads back.
public float roundUnorm8(float x) { return unorm8Value(unorm8Code(x)); }
public float4 roundUnorm84(float4 v) {
    return float4(roundUnorm8(v.x), roundUnorm8(v.y), roundUnorm8(v.z), roundUnorm8(v.w));
}

// ---- exact (R32Float, RGBA32Float, R32Uint) ------------------------------------------------------------------------

// A 32-bit float format holds every float: its rounding is the identity, and a fused kernel that elides such a product
// changes nothing by eliding it.
public float roundExact(float x) { return x; }
public float4 roundExact4(float4 v) { return v; }
