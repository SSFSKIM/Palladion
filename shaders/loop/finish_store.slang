// The finish as a picture of its own (finish.h): where several outputs read it, or an author's effects stand between its halves.
// A last number below 0 says that light has been bent towards the screen's peak already, which the outputs beside sRGB read.
#include "output_codes.slang"
#include "finish_picture.slang"

struct StorePush {
    uint64_t finish;  // of a Finish; an integer, since Metal allows no pointer to textures in a pushed block
    uint width, height;
    uint row0, rows;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<StorePush> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFinish(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y >= g.rows) return;
    const Finish f = *(Finish*)g.finish;
    const uint2 xy = uint2(t.x, g.row0 + t.y);
    g.output[xy] = float4(finished(f, xy), (f.flags & FINISH_FILM) != 0u ? -1.0 : 1.0);
}
