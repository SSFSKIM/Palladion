// A blurred frame's pixels under glass whose four samples differ by what shows: each goes through the view by itself, and an
// overlay's edge meets each apart (glass_pixel.slang writes them, regions/shutter.slang reads them). How many there are and
// three words more, a word for each pixel of the view, then the listed ones' samples: O.r O.g, O.b and the coverage of what
// has radiance, S.r S.g, S.b 0. There is room for one pixel in eight, and for more in a small picture (samplesRoom); where
// that is too little, every pixel's mean stands for its samples, so that no picture depends on who came first.
#pragma once
uint samplesRoom(uint2 size) { return min(size.x * size.y, max(size.x * size.y / 8u, 1u << 20u)); }  // shutter.cpp has it too
uint samplesFrom(uint2 size) { return (size.x * size.y + 3u) / 4u + 1u; }
// Whether light from `low` to `high` looks another one as a mean of light than as a mean of pictures, by about a code. The
// view is not known here: x / (1 + x) stands for it, of which a half of each gives away d^2 / (2 (1 + l) (1 + h) (2 + l + h)).
bool bends(float3 low, float3 high) {
    const float3 d = high - low;
    return any(128.0 * d * d > (1.0 + low) * (1.0 + high) * (2.0 + low + high));
}
// Whether a pixel's mean would show in the place of its samples: not over a slope of one surface, and most of glass is that.
// `lit`: O is light too (GLASS_ONE).
bool samplesShow(uint4 samples[4], bool lit) {
    float4 low = float4(1e30), high = float4(-1e30);
    float3 lowS = float3(1e30), highS = float3(-1e30);
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) {
        const uint4 w = samples[j];
        const float2 sb = unpackHalf2(w.w);
        const float4 a = float4(unpackHalf2(w.x), unpackHalf2(w.y));
        const float3 b = float3(unpackHalf2(w.z), sb.x);
        low = min(low, a), high = max(high, a), lowS = min(lowS, b), highS = max(highS, b);
    }
    const float4 apart = high - low;
    return apart.w > 1.0 / 512.0 || (!lit && any(apart.xyz > 1.0 / 512.0)) || bends(lowS, highS);
}
void putSamples(uint* list, uint2 size, uint2 xy, uint4 samples[4], bool lit) {
    uint at = 0u;
    if (samplesShow(samples, lit)) {
        InterlockedAdd(list[0], 1u, at);
        if (at < samplesRoom(size))
            [ForceUnroll] for (uint j = 0; j < 4u; ++j) ((uint4*)list)[samplesFrom(size) + 4u * at + j] = samples[j];
        ++at;
    }
    list[4u + xy.y * size.x + xy.x] = at;
}
// Whether a pixel that putSamples was given has samples of its own.
bool getSamples(uint* list, uint2 size, uint2 xy, out uint4 samples[4]) {
    const uint at = list == nullptr || list[0] > samplesRoom(size) ? 0u : list[4u + xy.y * size.x + xy.x];
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) samples[j] = at == 0u ? uint4(0u) : ((uint4*)list)[samplesFrom(size) + 4u * (at - 1u) + j];
    return at != 0u;
}
