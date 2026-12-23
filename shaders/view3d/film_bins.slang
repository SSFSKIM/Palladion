// Sets the bits of the 8 x 8s that a film covers whole, from the rows of them that films.cpp finds: a group to a row's part.
#include "scene_types.slang"
#include "shade.slang"
#include "flat_bins.slang"
struct FilmBins {
    FlatDraws* flats;
    uint* bins;
    uint2* spans;
    uint wide;   // 8 x 8s in a row of the picture
    uint count;  // of the spans
    uint first;  // the films' first record
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<FilmBins> g;

[shader("compute")]
[numthreads(32, 1, 1)]  // abi.h's kSpanBins
void csFilmBins(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint at = gid.y * 1024u + gid.x;
    if (at == 0u && lane == 0u) g.flats->bins = g.bins;
    if (at >= g.count) return;
    const uint2 span = g.spans[at];
    if (lane > (span.y & 0xffffu)) return;
    const uint k = g.first + (span.y >> 16), words = g.flats->words;
    const uint bin = flatStride(words) * ((span.x >> 16) * g.wide + (span.x & 0xffffu) + lane);
    if (words > 1u) InterlockedOr(g.bins[bin], 1u << (k / 32u));
    InterlockedOr(g.bins[bin + (words > 1u ? 1u : 0u) + k / 32u], 1u << (k & 31u));
}
