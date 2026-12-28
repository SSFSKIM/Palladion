// engine.cover2d: how much light a drawing stops, by cells of its own space (world_layout.h, COVER_ENDS; cover_read.slang).
//   coverLay    the alpha of its picture, a kept one's parts or one drawn for the frame, cell by cell
//   coverHalve  a level from the one before
#define LENS_COVER 1
#include "lens2d.slang"
#include "cover_read.slang"

// `from`: the first cell, in the picture's from its first part's corner; `reach`: how many each way are the drawing's.
uint alphaOf(uint2 at) {
    if (any(at >= g.reach)) return 0u;
    const int2 cell = int2(g.from) + int2(at), tile = cell >> 4;
    const Source source = Source(tile);
    const float a = layerFine(source.word) ? source.cell(uint2(cell & 15)).w : source.smooth(float2(cell & 15) + 0.5f).w;
    return uint(clamp(a, 0.0f, 1.0f) * 65535.0f + 0.5f);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void coverLay(uint i : SV_DispatchThreadID) {
    const uint across = g.size.x, first = 2u * i;
    if (first >= across * g.size.y) return;
    g.copy[i] = alphaOf(uint2(first % across, first / across)) | alphaOf(uint2((first + 1u) % across, (first + 1u) / across)) << 16;
}

uint2 logs() { return uint2(g.tiles & 0xFFFFu, g.tiles >> 16); }
uint meanOf(uint i, uint2 side) {
    const uint2 c = uint2(i % side.x, i / side.x), two = select(logs() >= g.reads, uint2(2u), uint2(1u));
    const uint2 before = coverSide(logs(), g.reads - 1u);
    uint* from = g.copy + coverMeans(logs(), g.reads - 1u);
    uint sum = 0u;
    for (uint y = 0u; y < two.y; ++y)
        for (uint x = 0u; x < two.x; ++x) {
            const uint k = (two.y * c.y + y) * before.x + two.x * c.x + x;
            sum += (from[k >> 1] >> (16u * (k & 1u))) & 0xFFFFu;
        }
    const uint many = two.x * two.y;
    return (sum + many / 2u) / many;
}
uint endsOf(uint i, uint2 side) {
    const uint2 c = uint2(i % side.x, i / side.x);
    const bool own = g.reads == COVER_ENDS;
    const uint2 each = own ? uint2(1u) << min(uint2(COVER_ENDS), logs()) : select(logs() >= g.reads, uint2(2u), uint2(1u));
    const uint2 before = coverSide(logs(), own ? 0u : g.reads - 1u);
    uint* from = g.copy + (own ? 0u : coverEnds(logs(), g.reads - 1u));
    uint low = 0xFFFFu, high = 0u;
    for (uint y = 0u; y < each.y; ++y)
        for (uint x = 0u; x < each.x; ++x) {
            const uint k = (each.y * c.y + y) * before.x + each.x * c.x + x;
            const uint w = own ? ((from[k >> 1] >> (16u * (k & 1u))) & 0xFFFFu) * 0x10001u : from[k];
            low = min(low, w & 0xFFFFu), high = max(high, w >> 16);
        }
    return low | high << 16;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void coverHalve(uint i : SV_DispatchThreadID) {
    const uint2 side = coverSide(logs(), g.reads);
    const uint cells = side.x * side.y;
    if (i >= cells) return;
    if ((i & 1u) == 0u) g.copy[coverMeans(logs(), g.reads) + (i >> 1)] = meanOf(i, side) | (i + 1u < cells ? meanOf(i + 1u, side) << 16 : 0u);
    if (g.reads >= COVER_ENDS) g.copy[coverEnds(logs(), g.reads) + i] = endsOf(i, side);
}
