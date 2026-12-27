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
    // Count zero is a range of light probes, independent of every other place
    // written in this pass. Its two header rows say how large it is.
    if (g.count == 0xffffffffu) {
        if (!lane) {
            g.to_[0]=uint4(0u);
            g.to_[1]=uint4(uint(uint64_t(g.from_)),uint(uint64_t(g.from_)>>32),0u,0u);
        }
        return;
    }
    if (g.count == 0u) {
        uint4* field = g.from_ + g.first;
        // The unused address pair carries the half-open range. Only
        // the first range writes the header, even for a one-site batch.
        if (!g.at[0] && lane < 2u) g.to_[lane] = field[lane];
        const uint site = uint(g.at[0]) + lane;
        if (site < uint(g.at[1]))
            wgProbe((float4*)g.from_, (float4*)(field+2), (float4*)(g.to_+2+site*(field[1].z/4u)), site);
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

// Constant angular rank and light family keep the quadratic moments,
// missing-sky quadrature and picture shoulder out of a plain wall's kernel.
groupshared float4 slices[PICTURE_WORDS];
[shader("compute")]
[numthreads(PICTURE_WORDS,1,1)]
void gather_plane(uint lane : SV_DispatchThreadID, uint local : SV_GroupIndex) {
    uint4* field=g.from_+g.first;
    if (!g.at[0] && lane<2u) g.to_[lane]=field[lane];
    uint site=uint(g.at[0])+lane/8u, stripe=lane%8u;
    if (site<uint(g.at[1])) {
        float4 part[10];
        wgSlice((float4*)g.from_, (float4*)(field+2),part,site,1u,true,stripe);
        slices[local]=part[0];
    }
    GroupMemoryBarrierWithGroupSync();
    if (stripe==0u && site<uint(g.at[1])) {
        float4 sample=slices[local];
        [ForceUnroll] for(uint j=1;j<8;++j) sample.xyz+=slices[local+j].xyz;
        g.to_[2+site]=asuint(sample);
    }
}
[shader("compute")]
[numthreads(PICTURE_WORDS,1,1)]
void gather_figure(uint lane : SV_DispatchThreadID) {
    uint4* field=g.from_+g.first;
    if (!g.at[0] && lane<2u) g.to_[lane]=field[lane];
    const uint site=uint(g.at[0])+lane;
    if (site<uint(g.at[1]))
        wgProbe((float4*)g.from_, (float4*)(field+2), (float4*)(g.to_+2+site*10u),site,10u,true);
}
