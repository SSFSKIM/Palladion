// The tiles of eight by eight pixels that show a surface given as a formula, a list for each kernel that answers for some of
// them (formula_hits.slang). A tile that shows several kernels' is in each one's list.
import palladion.gpu.push;
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "surfaces.slang"
#include "formula_table.slang"

struct Tiles {
    Shaded* shaded;
    FormulaTable table;
    uint* lists;         // kHitHead words for each list, all 0 before; then each one's tiles, x | y << 16
    uint4* rest;
    [MayBeNull] uint* moved;  // where hits are moved to (moved_place.slang), or null: 0 for every surface that no kernel moves
    uint lists_count, room;  // and the tiles that each has room for
    uint width, height;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
[[vk::push_constant]] ConstantBuffer<Tiles> g;
groupshared uint shown;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFormulaTiles(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane == 0u) shown = 0u;
    GroupMemoryBarrierWithGroupSync();
    const Surfaces surfaces = { g.rest, g.k, g.s, g.more };
    if (all(t.xy < uint2(g.width, g.height))) {
        const uint pixel = t.y * g.width + t.x, count = surfaceCount(surfaces, int2(t.xy));
        if (g.moved != nullptr) g.moved[pixel] = 0u;
        uint mine = 0u;
        for (uint k = 0u; k < count; ++k) {
            const Surface s = surfaceAt(surfaces, int2(t.xy), k);
            if (g.moved != nullptr && k > 0u) g.moved[g.width * g.height + s.index] = 0u;
            FormulaRange* of = g.table.of(chunkOf(g.shaded, s.triangle));
            if (of != nullptr) mine |= 1u << of->list;
        }
        if (mine != 0u) InterlockedOr(shown, mine);
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0u) return;
    for (uint left = shown; left != 0u; left &= left - 1u) {
        const uint list = firstbitlow(left);
        uint* head = g.lists + kHitHead * list;
        uint at;
        InterlockedAdd(head[3], 1u, at);
        g.lists[kHitHead * g.lists_count + list * g.room + at] = group.x | group.y << 16;
        InterlockedMax(head[0], min(at + 1u, kHitAcross));
        InterlockedMax(head[1], at / kHitAcross + 1u);
        InterlockedMax(head[2], 1u);
    }
}
