// The light that strands send to a surface among them: what has come round in their body's cells (frame.h.slang), as a surface there has it. It is told as a share of
// what the lamp, or the sky, gives an open surface that lies as this one does, for that is what a view's products of light say: its brightness alone, not its colour.
#pragma once
#include "frame.h.slang"

// Where a place of the rows' space lies among the cells; and whether light is known there: those that somebody sees have it, and all beside them.
bool sentAt(StrandsWork* w, float3 row, out float3 at) {
    at = (row - w->from) / w->cell * w->per;
    if (any(at < w->least) || any(at > w->most)) return false;
    const uint bit = bitOf(uint3(clamp(at, 0.0, float(kGrid) - 1.0)));
    return (w->seen[bit >> 5] >> (bit & 31u) & 1u) != 0u;
}
// How bright what has come round, of the volume and the one after it, makes a surface that faces `n`: by how much light there is and the mean of its ways.
float sentOn(DescriptorHandle<Texture2D<float4>> t, DescriptorHandle<SamplerState> s, float2 perTexel, LightAt at, uint volume, float3 n) {
    const float much = skyLuma(lightIn(t, s, perTexel, at, volume).rgb);
    return much > 0.0 ? much * max(0.25 + 0.5 * dot(lightIn(t, s, perTexel, at, volume + 1u).xyz, n), 0.0) : 0.0;
}
