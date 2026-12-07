// Draws workstream: the draw table read through uniform buffers instead of a storage buffer. The table is cut into
// chunks of kDrawChunk records (48 KiB, under every device's 64 KiB uniform-buffer range); a bind group per chunk is set
// once per kDrawChunk draws and the record is chunk[firstInstance % kDrawChunk]. Pairs with fsDrawColor.
#include "draws_common.slang"

static const uint kDrawChunk = 1024;
struct DrawChunk { DrawRec recs[kDrawChunk]; };
struct ChunkParams { ConstantBuffer<DrawChunk> chunk; };
ParameterBlock<ChunkParams> gChunk;

[shader("vertex")]
DrawVOut vsDrawTableUbo(float2 p : POSITION, uint iid : SV_VulkanInstanceID) {
    DrawRec d = gChunk.chunk.recs[iid % kDrawChunk];
    return placeDraw(d.rect, d.color, d.meta, p);
}
