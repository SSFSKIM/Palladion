// The same row's finish in the ordinary raster and on its painted tile.
// The caller supplies Look, surface_image.slang and light_colour.slang.
#pragma once
Look finishOf(Look look, uint own[5], float* values, uint row) {
    const uint kNone = 0xffffffffu;
    for (uint k = 0; k < 3; ++k) {
        if (own[0] != kNone) look.base[k] = values[own[0] + 3 * row + k];
        if (own[3] != kNone) look.emission[k] = values[own[3] + 3 * row + k];
    }
    const uint flags = look.meta[0];
    if (own[0] != kNone && (flags & LOOK_SHOWN) == 0u && !lookTurnsAtPixel(flags)) {
        const float3 light = toLight(float3(look.base[0], look.base[1], look.base[2]));
        for (uint k = 0; k < 3; ++k) look.base[k] = light[k];
    }
    if (own[3] != kNone && (flags & LOOK_SHOWN) == 0u && !emissionTurnsAtPixel(flags)) {
        const float3 light = toLight(float3(look.emission[0], look.emission[1], look.emission[2]));
        for (uint k = 0; k < 3; ++k) look.emission[k] = light[k];
    }
    if (own[1] != kNone) look.params[0] = values[own[1] + row];
    if (own[2] != kNone) look.emission[3] = values[own[2] + row];
    if (own[4] != kNone) look.base[3] *= saturate(values[own[4] + row]);
    return look;
}
