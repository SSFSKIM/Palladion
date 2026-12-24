// The view "Khronos PBR Neutral" (the look "vivid"), from Khronos's specification of the operator
// (https://github.com/KhronosGroup/ToneMapping, PBR_Neutral, Apache License 2.0, whose text is
// cpp/render/frame/colour/LICENSE-Apache-2.0.txt; rewritten here, with the same constants): below its shoulder a
// surface's base colour under white light of unit irradiance is shown as written, because the
// constant 4% that a dielectric reflects is taken off; above it the peak is compressed and fades to
// white. It has max and min over the channels, which no OpenColorIO operator has, so it is written
// here. Like an OpenColorIO view it gives sRGB-encoded values: pld-ocio-views puts it in the table
// of views and hashes this file, and the frame pipeline's test holds it to a float64 copy.
float3 pbrNeutral(float3 c) {
    const float kStart = 0.8 - 0.04, kDesaturation = 0.15;
    c = max(c, 0.0);
    const float x = min(c.r, min(c.g, c.b));
    c -= x < 0.08 ? x - 6.25 * x * x : 0.04;
    const float peak = max(c.r, max(c.g, c.b));
    if (peak >= kStart) {
        const float d = 1.0 - kStart;
        const float shown = 1.0 - d * d / (peak + d - kStart);
        c = lerp(c * (shown / peak), float3(shown), 1.0 - 1.0 / (kDesaturation * (peak - shown) + 1.0));
    }
    c = saturate(c);
    return float3(c.r <= 0.0031308 ? 12.92 * c.r : 1.055 * pow(c.r, 1.0 / 2.4) - 0.055,
                  c.g <= 0.0031308 ? 12.92 * c.g : 1.055 * pow(c.g, 1.0 / 2.4) - 0.055,
                  c.b <= 0.0031308 ? 12.92 * c.b : 1.055 * pow(c.b, 1.0 / 2.4) - 0.055);
}
