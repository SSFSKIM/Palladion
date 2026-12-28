// The light that a pixel of an overlay gives where its colour is brighter than white, for what starts from light (the finish's
// glow and veil). An overlay averages a shape's cover with the encoded colours below, as design tools do: of a lamp of 1000
// times white that covers half of a pixel the picture shows 180, and of a lamp narrower than two pixels it shows more or less of
// it as the lamp moves. The record still has the cover, so this gives the light by it: half of the thousand.
//
// Only of an edge, where the cover goes from the pixel's to nothing within one: a lamp that is drawn to fade away over some
// pixels gives what is shown. And only over an empty background, where the record's cover is the lamp's: over something opaque
// it is 1, and the lamp gives what is shown there too.
//
// The includer has overlay_record.slang and overlay_over.slang.
#pragma once
// How much of a pixel a lamp of the colour `code` covers at most, or what is added there would be of it.
float lampThere(uint4 record, float code) {
    const float2 rg = unpackHalf2(record.x), ba = unpackHalf2(record.y);
    return max(max(max(rg.x, rg.y), ba.x) / code, ba.y);
}
// `o`, `a`: the pixel's own record, as unpackOverlay has it. `shown`: the picture there.
float3 lampLight(uint4* pixels, uint4* tiles, int2 xy, int2 extent, float3 o, float a, float3 shown) {
    const float most = max(max(o.x, o.y), o.z);
    // Above 64, coverage2d's kAboveWhite, it is light that was added over the edge of something else.
    if (!(most > a) || !(a < 1.0) || most > 64.0 * a) return shown;
    float least = a;
    static const int2 kBeside[4] = {int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1)};
    [ForceUnroll] for (uint k = 0; k < 4u; ++k) {
        const int2 at = xy + kBeside[k];
        if (all(at >= 0) && all(at < extent)) least = min(least, lampThere(overlayRecord(pixels, tiles, uint2(at), uint(extent.x)), most / a));
    }
    return max(shown, a * srgbDecode(o / a) * saturate(2.0 - 4.0 * least / a));
}
