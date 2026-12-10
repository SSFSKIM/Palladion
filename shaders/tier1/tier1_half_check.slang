// The device's half conversions against the rule's (C1 FD10, Rounding): a check the frame's GPU test
// runs on every GPU host (pld_render_frame_gpu_test, HalfDecode), compiled by the same toolchain and
// the same module options as every pass that includes half16.slang. No pass uses this module.
#include "half16.slang"

struct HalfCheck {
    RWStructuredBuffer<uint> out;
};
ParameterBlock<HalfCheck> gCheck;

// Thread t decodes the word t | (t ^ 0xFFFF) << 16 through unpackHalf2, the decode every pass uses
// (h2f is its low half), so each of the 65,536 halves is read in both positions of a word:
// out[2t] = the low half's float bits, out[2t + 1] = the high half's.
[shader("compute")]
[numthreads(64, 1, 1)]
void csHalfDecode(uint3 id : SV_DispatchThreadID) {
    uint t = id.x;
    if (t >= 65536u) return;
    float2 v = unpackHalf2(t | ((t ^ 0xFFFFu) << 16));
    gCheck.out[2u * t] = asuint(v.x);
    gCheck.out[2u * t + 1u] = asuint(v.y);
}
