// Which tiles of the cards' pictures the frame has to draw: opaque ones for the opaque raster, partly covered ones for the
// see-through lists, each joined along its row into runs of at most kRun; a tile that shows nothing is in neither. The
// runs of the first kind fill the list from its start, the others from its end, and each kind's indirect draw counts them.
// A dispatch is one part of one card's picture.
#include "scene_types.slang"
#include "shade.slang"
#include "layer_layout.slang"
static const uint kRun = 16u;  // abi.h's kRunTiles
struct SortCards {
    Shaded* shaded;
    uint2* runs;
    uint* args;       // two indirect draws
    uint card;
    uint product;     // among the pictures
    uint4 shown;      // tiles of the part, from and up to
    uint2 at;         // the part's first tile, from the picture's first part
    uint across;      // tiles in a row of the part
    uint capacity;    // of the list
};
[[vk::push_constant]] ConstantBuffer<SortCards> g;

void put(uint kind, uint from, uint count, uint y) {
    uint k;
    InterlockedAdd(g.args[kind == 1u ? 1u : 5u], 1u, k);
    const uint2 at = g.at + uint2(from, y);
    g.runs[kind == 1u ? k : g.capacity - 1u - k] = uint2(g.card << 16 | count, at.y << 16 | at.x);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csSortCards(uint3 t : SV_DispatchThreadID) {
    const uint first = g.shown.x + kRun * t.x, y = g.shown.y + t.y;
    if (y >= g.shown.w || first >= g.shown.z) return;
    // CardPicture::products is the same for all: the pictures follow the meshes and the surfaces.
    uint* cards = (uint*)(g.shaded->chunks + g.shaded->count);
    uint* words = ((MeshWords*)(g.shaded + 1))[cards[8u * g.card + 7u] + g.product].words;
    const uint end = min(first + kRun, g.shown.z);
    uint kind = 0u, from = first;
    for (uint x = first; x <= end; ++x) {
        uint now = 0u;
        if (x < end) {
            const uint word = words[y * g.across + x];
            now = (word & 7u) == LAYER_EMPTY ? 0u : (word & LAYER_OPAQUE) != 0u ? 1u : 2u;
        }
        if (now == kind) continue;
        if (kind != 0u) put(kind, from, x - from, y);
        kind = now, from = x;
    }
}
