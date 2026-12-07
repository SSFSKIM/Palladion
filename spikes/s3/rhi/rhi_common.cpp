#include "rhi.h"

namespace rhi {

const FormatInfo& formatInfo(Format f) {
    static const FormatInfo table[] = {
        /* Undefined      */ {0, false, false, false, "undefined"},
        /* R8Unorm        */ {1, false, false, false, "r8unorm"},
        /* RGBA8Unorm     */ {4, false, false, false, "rgba8unorm"},
        /* RGBA8UnormSrgb */ {4, false, false, false, "rgba8unorm-srgb"},
        /* RGBA8Uint      */ {4, false, true, false, "rgba8uint"},
        /* R16Uint        */ {2, false, true, false, "r16uint"},
        /* RG16Uint       */ {4, false, true, false, "rg16uint"},
        /* R16Float       */ {2, false, false, false, "r16float"},
        /* RG16Float      */ {4, false, false, false, "rg16float"},
        /* RGBA16Float    */ {8, false, false, false, "rgba16float"},
        /* R32Uint        */ {4, false, true, false, "r32uint"},
        /* R32Float       */ {4, false, false, true, "r32float"},
        /* RG32Float      */ {8, false, false, true, "rg32float"},
        /* RGBA32Float    */ {16, false, false, true, "rgba32float"},
        /* Depth32Float   */ {4, true, false, false, "depth32float"},
        /* BGRA8Unorm     */ {4, false, false, false, "bgra8unorm"},
        /* RG8Unorm       */ {2, false, false, false, "rg8unorm"},
        /* R16Unorm       */ {2, false, false, false, "r16unorm"},
        /* RG16Unorm      */ {4, false, false, false, "rg16unorm"},
    };
    return table[static_cast<uint32_t>(f)];
}

} // namespace rhi
