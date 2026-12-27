//! targets spirv
// Between those who ask and the authors' kernels (asked.slang): how large the dispatches are that go over a turn's lists, each shader's
// and the asker's own over all of them; and the other turn's lists made empty.
import palladion.shader;
import palladion.graph.material_points;
import palladion.gpu.push;
#include "asked.slang"

struct Groups {
    Asks* asks;
    uint4* groups;  // of each dispatch for the shaders three words and how many runs it has; and then of the asker's own
    uint turn;
    uint across;    // how many of the asker's groups are in a row
};
[[vk::push_constant]] ConstantBuffer<Groups> g;

[shader("compute")]
[numthreads(1, 1, 1)]
void csGroups() {
    Asks* a = g.asks;
    for (uint k = 0u; k < min(a->codes, kMostAskedCodes); ++k) {
        const uint runs = (min(a->counts[g.turn][k].load(), a->slots) + kRunPoints - 1u) / kRunPoints, most = 1u << a->cut[k].x;
        for (uint at = a->cut[k].y, from = 0u; at < min(a->cut[k + 1u].y, a->slabs); ++at, from += most) {
            const uint of = runs > from ? min(runs - from, most) : 0u;
            g.groups[at] = uint4(64u, (of + 63u) / 64u, of != 0u ? 1u : 0u, of);
        }
    }
    const uint all = (min(a->counts[g.turn][a->codes].load(), a->slots) + 63u) / 64u;
    g.groups[a->slabs] = uint4(min(all, g.across), (all + g.across - 1u) / g.across, all != 0u ? 1u : 0u, 0u);
    for (uint k = 0u; k <= min(a->codes, kMostAskedCodes); ++k) a->counts[g.turn ^ 1u][k].store(0u);
}
