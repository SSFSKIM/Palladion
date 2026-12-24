// A blurred frame's pixels under glass whose four samples differ, where the steps of the shutter have overlays of their own:
// an overlay's edge meets each sample apart (glass_pixel.slang writes them, regions/shutter.slang reads them). How many there
// are and three words more, a word for each pixel of the view, then the listed ones' samples: O.r O.g, O.b and the coverage
// of what has radiance, S.r S.g, S.b 0. There is room for one pixel in eight; where that is too little, every pixel's mean
// stands for its samples, so that no picture depends on who came first.
#pragma once
uint samplesFrom(uint2 size) { return (size.x * size.y + 3u) / 4u + 1u; }
void putSamples(uint* list, uint2 size, uint2 xy, uint4 samples[4]) {
    uint at = 0u;
    if (any(samples[1] != samples[0]) || any(samples[2] != samples[0]) || any(samples[3] != samples[0])) {
        InterlockedAdd(list[0], 1u, at);
        if (at < size.x * size.y / 8u)
            [ForceUnroll] for (uint j = 0; j < 4u; ++j) ((uint4*)list)[samplesFrom(size) + 4u * at + j] = samples[j];
        ++at;
    }
    list[4u + xy.y * size.x + xy.x] = at;
}
// Whether a pixel that putSamples was given has samples of its own.
bool getSamples(uint* list, uint2 size, uint2 xy, out uint4 samples[4]) {
    const uint at = list == nullptr || list[0] > size.x * size.y / 8u ? 0u : list[4u + xy.y * size.x + xy.x];
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) samples[j] = at == 0u ? uint4(0u) : ((uint4*)list)[samplesFrom(size) + 4u * (at - 1u) + j];
    return at != 0u;
}
