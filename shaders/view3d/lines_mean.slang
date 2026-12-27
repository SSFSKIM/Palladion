// The lines of a frame whose shutter is looked up in few views, over all of the shutter: the mean of its parts' pictures (lines_draw.slang, with
// THREADS). For what begins the glow from them (loop/finish_light.slang), where a picture is a node's product and has few parts.
#include "lines.h.slang"
struct Push {
    uint width, height;
    DescriptorHandle<Texture2D<float4>> part0, part1, part2, part3;
    DescriptorHandle<RWTexture2D<float4>> to;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void csLinesMean(uint3 at : SV_DispatchThreadID) {
    if (at.x >= g.width || at.y >= g.height) return;
    const int3 p = int3(int2(at.xy), 0);
    g.to[at.xy] = (g.part0.Load(p) + g.part1.Load(p) + g.part2.Load(p) + g.part3.Load(p)) / float(LINE_PARTS);
}
