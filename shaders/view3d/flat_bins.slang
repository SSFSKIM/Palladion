// Which flat and see-through things the resolve reads at a pixel: a bit for each, for each 8 x 8 pixels. After shade.slang.
#pragma once
// Before Shaded.
struct FlatDraws {
    uint draw[4];   // the indirect draw of the cards' opaque runs
    uint* bins;     // a bit for each thing in the order of the records, for each 8 x 8 pixels: whether it may show there
    uint* films;    // FilmSight, then a Film for each
    uint words;     // of the bits there; of more than one, a word goes before them that says which are not zero. None: nothing shows
    uint ordered;   // whether the records are in the order of depth at every pixel, the nearest first
    uint cards;     // the records that are cards; the films' follow
    uint pad;
};
FlatDraws* flatDraws(Shaded* v) { return (FlatDraws*)(uint64_t(v) - 48ull); }
struct FilmSight { float4 across, down, ahead; };
struct Film {
    float3 depth;   // along x and y, and at the picture's middle
    uint draw;
    float3 normal;  // in the scene, not of length one
    uint front;     // it winds as front faces do
};
uint flatStride(uint words) { return words > 1u ? words + 1u : words; }
// Where the bits of a pixel's 8 x 8 begin.
uint* flatBin(FlatDraws* d, uint across, uint2 p) { return d->bins + flatStride(d->words) * (p.y / 8u * ((across + 7u) / 8u) + p.x / 8u); }
bool flatHas(FlatDraws* d, uint across, uint2 p, uint k) {
    const uint words = d->words;
    return (flatBin(d, across, p)[(words > 1u ? 1u : 0u) + k / 32u] >> (k & 31u) & 1u) != 0u;
}
