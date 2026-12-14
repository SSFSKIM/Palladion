// The targets' own conversions (not a kernel module; imported by fused_hw8.slang, fused_hw16.slang and cost_hw.slang):
// recorded variants beside the required cases (graph-check's HardwareRoundingRecorded and graph-cost's pair), which
// keep roundUnorm8 and roundHalf, the forms' integer-built functions. A kernel here applies the device's conversion in
// place of the form's function where the product is elided, on the unrounded value, so its record says whether the
// device's own conversion would have agreed with the forms'.
//  - 8-bit: GLSL.std.450 PackUnorm4x8 and UnpackUnorm4x8 on SPIR-V; pack_float_to_unorm4x8 and unpack_unorm4x8_to_float
//    on Metal.
//  - binary16: the device cast, what roundHalf was before it was built from integers: GLSL.std.450 PackHalf2x16 and
//    UnpackHalf2x16 on SPIR-V (which both Vulkan drivers of the first runs dropped), a conversion to half and back on
//    Metal; without roundHalf's clamp to 65504.
module hwround;

uint hwPack8(float4 v) {
    __target_switch {
    case spirv: return spirv_asm { result:$$uint = OpExtInst glsl450 PackUnorm4x8 $v };
    case metal: __intrinsic_asm "pack_float_to_unorm4x8($0)";
    }
}
float4 hwUnpack8(uint p) {
    __target_switch {
    case spirv: return spirv_asm { result:$$float4 = OpExtInst glsl450 UnpackUnorm4x8 $p };
    case metal: __intrinsic_asm "unpack_unorm4x8_to_float($0)";
    }
}
float hwHalf(float x) {
    __target_switch {
    case spirv:
        const float2 v = float2(x, 0.0);
        const uint h = spirv_asm { result:$$uint = OpExtInst glsl450 PackHalf2x16 $v };
        return (spirv_asm { result:$$float2 = OpExtInst glsl450 UnpackHalf2x16 $h }).x;
    case metal: __intrinsic_asm "float(half($0))";
    }
}

public float4 hwRoundUnorm84(float4 v) { return hwUnpack8(hwPack8(v)); }
public float4 hwRoundHalf4(float4 v) { return float4(hwHalf(v.x), hwHalf(v.y), hwHalf(v.z), hwHalf(v.w)); }
