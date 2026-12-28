// Which tiles of engine.solids the light round lines asks (cpp's lines_halo.cpp): those where there is some of it, and something stands that may hide some.
import palladion.gpu.push;
#include "lines_halo.h.slang"
#include "../regions/solids.h.slang"
struct Push {
    SolidTile* solids;
    uint* asked;
    uint2 size;
    HALO_AT_FIELDS
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const float kLeastLight = 1.0 / 2048.0;

[shader("compute")]
[numthreads(8, 8, 1)]
void csAsks(uint3 id : SV_DispatchThreadID) {
    const uint2 tiles = (g.size + kSolidTile - 1u) / kSolidTile;
    if (any(id.xy >= tiles)) return;
    const uint n = id.y * tiles.x + id.x;
    const HaloAt at = HALO_AT(g);
    const SolidTile tile = g.solids[n];
    // The cells that a pixel of it reads.
    const float2 low = float2(id.xy * kSolidTile), last = 1.0 / at.perCell - 1.0;
    const int2 from = int2(clamp(floor((low - at.from) * at.perPixel - 1.5), 0.0, last)), to = int2(clamp(ceil((low + float(kSolidTile) - at.from) * at.perPixel + 0.5), 0.0, last));
    float most = 0.0;
    bool hides = false;
    [loop] for (int y = from.y; y <= to.y; ++y)
        [loop] for (int x = from.x; x <= to.x; ++x) {
            const float3 light = at.light.Load(int3(x, y, 0)).rgb;
            most = max(most, max(max(light.r, light.g), light.b));
            const float4 where = at.where.Load(int3(x, y, 0));
            hides = hides || where.x - 3.0 * where.y < tile.most * min(1.0 + 2.0 * tile.lean * (abs(where.z) + abs(where.w)), 2.0);
        }
    uint word = 0u;
    if (most > kLeastLight) word = (hides ? ASKS_SOLID : 0u) | (tile.veiled != 0u ? ASKS_VEIL : 0u);
    g.asked[n] = word;
}
