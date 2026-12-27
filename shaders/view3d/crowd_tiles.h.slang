// The texels of copies of flat pictures whose light their author's own shader says: which of them are asked for, once a frame,
// and where the answers go. The one layout of cpp's crowd_tiles.h; the crowd's list writes it, and whatever works out materials
// answers with one record a texel.
//
// The product, crowd_tiles.v1: `tiles`, a CrowdTiles and then its CrowdTile records, in the order of `first`; and `blocks`, for
// every kTileBlock texels the tile that the first of them is in. The answer has `texels` records in the same order.
#pragma once
static const uint kTileBlock = 64u;
struct CrowdTiles {
    uint3 groups;    // to be dispatched: a group for each block
    uint tiles;
    uint texels;     // no more than the node's parameter says
    uint pad, pad2, pad3;
};
struct CrowdTile {
    float3 corner;   // in the scene's space of StepUniforms, in the middle of the shutter: a place is
    uint draw;       // (the scene's draw, as in each_draw)
    float3 across;   // corner + u across + v up, u and v from 0 to 1,
    uint row;        // (of its table: engine.rows' values are by it)
    float3 up;       // which are FlatPicture's two sides too
    uint first;      // of its texels in the answer, which lie row by row
    uint size;       // width, and height << 16
    uint child;      // which of the things that the rows show
    uint2 at;        // where the crowd puts it for itself
};
CrowdTile* crowdTiles(CrowdTiles* head) { return (CrowdTile*)(head + 1); }
uint2 tileSize(CrowdTile t) { return uint2(t.size & 0xFFFFu, t.size >> 16); }
// Which share of a side a texel stands for, and by how much the next one differs. One of 1 is the whole side's middle; else there is
// one more past each end, which shows what the end shows.
float tileShare(uint x, uint n) { return n < 3u ? (float(x) + 0.5) / float(n) : saturate((float(x) - 0.5) / float(n - 2u)); }
float tileStep(uint n) { return 1.0 / float(n < 3u ? n : n - 2u); }
// The tile that a texel is in.
uint tileOf(CrowdTiles* head, uint* blocks, uint texel) {
    uint t = blocks[texel / kTileBlock];
    while (t + 1u < head->tiles && crowdTiles(head)[t + 1u].first <= texel) ++t;
    return t;
}
