// Shared helpers for the S3 prototype shaders. Included textually (#include) by each shader file.
#pragma once

// Multisampled loads. Slang 2026.17's Metal target emits Texture2DMS.Load with signed coordinates
// (`tex.read(int2, uint)`), which the Metal compiler rejects; these wrappers emit the unsigned form there
// and plain Load everywhere else. Texture2DMS.GetDimensions is also broken on that target (it emits
// get_width(0)), so sizes come from uniforms instead.
float4 loadMS(Texture2DMS<float4> t, int2 p, int s) {
    __target_switch {
    case metal: __intrinsic_asm "$0.read(uint2($1), uint($2))";
    default: return t.Load(p, s);
    }
}
uint2 loadMS(Texture2DMS<uint2> t, int2 p, int s) {
    __target_switch {
    case metal: __intrinsic_asm "$0.read(uint2($1), uint($2)).xy";
    default: return t.Load(p, s);
    }
}
float loadMS(Texture2DMS<float> t, int2 p, int s) {
    __target_switch {
    case metal: __intrinsic_asm "$0.read(uint2($1), uint($2)).x";
    default: return t.Load(p, s);
    }
}
