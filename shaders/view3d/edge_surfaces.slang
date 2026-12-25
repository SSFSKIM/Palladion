#pragma once
// For who looks a view's pixels up one by one (lens.slang): after the four samples of a cleaned pixel's record its surfaces, by their areas. A
// pixel that has them says so in this bit of its number. The largest come first; one with no area ends them.
static const uint kEdgeSurfaces = 1u << 31u;
struct EdgeSurface {
    uint light, more;  // halves: its radiance; and its share of the pixel
    float depth;       // the raster's
    uint draw;         // one more; 0: the background
};
