// How much of a lamp's light arrives at a place: by the lamp's map, over a tent of three texels, whose four by four are of even
// share for anything that repeats every three (fsSunSheer's pattern for what lets some light through).
static float3 litAt = float3(0.0);  // the place, of the surface at hand
[ForceInline]
float lampArrives(uint k, float3 n) {
    SunMap* sun = gScene.sun;
    if (sun == nullptr || sun->lamp != k + 1u) return 1.0;
    const float4 clip = clipAt((StepUniforms*)sun, litAt + n * (1.5 * sun->texel));
    const float2 at = float2(clip.x * 0.5 + 0.5, 0.5 - clip.y * 0.5) * sun->size - 1.5;
    const float2 base = floor(at), f = at - base;
    if (any(base < 0.0) || any(base + 3.0 >= sun->size)) return 1.0;
    const float wx[4] = { 1.0 - f.x, 1.0, 1.0, f.x }, wy[4] = { 1.0 - f.y, 1.0, 1.0, f.y };
    // What stands in the light on a surface and meets it is before the lines beside the place's own, and throws no shadow there: each
    // texel away counts as two deeper, as a face that looks past the lamp by 63 degrees is.
    const float4 dx = abs(float4(-1.0, 0.0, 1.0, 2.0) - f.x), dy = abs(float4(-1.0, 0.0, 1.0, 2.0) - f.y);
    const float z = clip.z + sun->slack;
    float lit = 0.0;  // where nothing stands the map has 0, and all that casts is nearer, but not all that is lit
    [ForceUnroll] for (uint j = 0; j < 4; ++j)
        [ForceUnroll] for (uint i = 0; i < 4; ++i)
            lit += wx[i] * wy[j] * (gScene.sunDepth.Load(int3(int2(base) + int2(i, j), 0)) <= max(z + 2.0 * sun->slack * (dx[i] + dy[j]), 0.0) ? 1.0 : 0.0);
    return lit / 9.0;
}
