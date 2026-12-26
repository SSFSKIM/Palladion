// N5: the places of a step's blurred pictures and images (paint_layout.h) with the addresses in them, which only a pass's
// recording knows. A dispatch writes the few places whose addresses its push block holds.
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/paint_layout.h"

#include "../../cpp/render/coverage2d/src/wide_gather.h"
struct Places {
    uint4* from_;  // as the CPU laid them out
    uint4* to_;
    uint first;
    uint count;    // 4 at most
    uint64_t at[4 * PLACE_ADDRESSES];
};
[[vk::push_constant]] ConstantBuffer<Places> g;

[shader("compute")]
[numthreads(PICTURE_WORDS, 1, 1)]  // four places
void picture_places(uint lane : SV_DispatchThreadID) {
    // Count zero is a whole light field, independent of every other place
    // written in this pass. Its two header rows say how large it is.
    if (g.count == 0u) {
        uint4* field = g.from_ + g.first;
        if (lane < 2u) g.to_[lane] = field[lane];
        if (lane < field[1].x * field[1].y)
            wgProbe((float4*)g.from_, (float4*)(field+2), (float4*)(g.to_+2+lane*(field[1].z/4u)), lane);
        return;
    }
    static const uint kAt[PLACE_ADDRESSES] = PLACE_ADDRESS;
    const uint nth = lane / (PICTURE_WORDS / 4), row = lane % (PICTURE_WORDS / 4);
    if (nth >= g.count) return;
    uint4 v = g.from_[g.first * (PICTURE_WORDS / 4) + lane];
    [ForceUnroll] for (uint k = 0u; k < PLACE_ADDRESSES; ++k) {
        if (row != kAt[k] / 4u) continue;
        const uint64_t at = g.at[PLACE_ADDRESSES * nth + k];
        if ((kAt[k] & 3u) == 0u) v.xy = uint2(uint(at), uint(at >> 32));
        else v.zw = uint2(uint(at), uint(at >> 32));
    }
    g.to_[g.first * (PICTURE_WORDS / 4) + lane] = v;
}
