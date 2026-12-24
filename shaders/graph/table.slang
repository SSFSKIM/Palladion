// graph-check's table arm (C12 N3, PassTemplate::table; cpp/graph/check/kinds.cpp's register_lifetime): a list of
// pictures summed by a pass cut into chunks, whose list and range are in the chunk's own row of a table and not in its push. The
// pictures are added in the list's order, each sum rounded once, so the CPU gives the same words.
import testops;

// A row: a head, then a handle a picture. `bias` is 0, and what the row held where its callback left it out.
struct RowHead {
    uint first;  // the chunk's first texel, row by row
    uint texels;
    uint pictures;
    uint bias;
};
struct PicturesPush {
    RowHead* head;
    uint64_t pictures;  // of the handles; an integer, since Metal allows no pointer to textures in a pushed block
    uint width;
    uint pad;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<PicturesPush> gPictures;

[shader("compute")]
[numthreads(64, 1, 1)]
void csPictures(uint3 t : SV_DispatchThreadID) {
    const RowHead head = gPictures.head[0];
    if (t.x >= head.texels) return;
    const uint2 at = uint2((head.first + t.x) % gPictures.width, (head.first + t.x) / gPictures.width);
    float4 v = float4(float(head.bias & 255u) * (1.0 / 256.0));
    DescriptorHandle<Texture2D<float4>>* pictures = (DescriptorHandle<Texture2D<float4>>*)gPictures.pictures;
    for (uint k = 0; k < head.pictures; ++k) v += pictures[k].Load(int3(int2(at), 0));
    gPictures.output[at] = v;
}
