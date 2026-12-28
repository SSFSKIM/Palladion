// The light that strands send to a surface among them: what has come round in their body's cells (frame.h.slang), as a surface there has it. It is told as a share of
// what the lamp, or the sky, gives an open surface that lies as this one does, for that is what a view's products of light say: its brightness alone, not its colour.
#pragma once
#include "frame.h.slang"

// Where a place of the rows' space lies among the cells; and how much of the light in them is for a surface there, whose half sphere the strands leave so open: all
// of it, but where hardly any strand stands before it. Light is known in the cells where somebody sees strands and in all beside them; past those it goes to nothing.
float sentAt(StrandsWork* w, float3 row, float open, out float3 at) {
    at = (row - w->from) / w->cell * w->per;
    if (open > 0.999 || any(at < w->least - 0.5) || any(at > w->most + 0.5)) return 0.0;
    const float3 x = clamp(at - 0.5, 0.0, float(kGrid) - 1.001), low = floor(x), f = x - low;
    float sum = 0.0;
    [ForceUnroll] for (uint j = 0; j < 8u; ++j) {
        const uint3 up = uint3(j, j >> 1, j >> 2) & 1u;
        const float3 r = select(up != 0u, f, 1.0 - f);
        sum += float(seenIn(w, bitOf(uint3(low) + up))) * r.x * r.y * r.z;
    }
    return sum / 255.0 * saturate(4.0 * (1.0 - open));
}
// How bright what has come round, of the volume and the one after it, makes a surface that faces `n`: by how much light there is and the mean of its ways.
float sentOn(DescriptorHandle<Texture2D<float4>> t, DescriptorHandle<SamplerState> s, float2 perTexel, LightAt at, uint volume, float3 n) {
    const float much = skyLuma(lightIn(t, s, perTexel, at, volume).rgb);
    return much > 0.0 ? much * max(0.25 + 0.5 * dot(lightIn(t, s, perTexel, at, volume + 1u).xyz, n), 0.0) : 0.0;
}
