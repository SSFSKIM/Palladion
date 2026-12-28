// How wide a point spreads behind a lens that is open: the radius of its disc, px, positive before what is in focus and negative
// behind it. A point `o` of the lens (right and down, of a unit disc) sees what the middle of the lens shows at `q` at the pixel
// q - o * disc. `lens`: kr and one over the distance in focus, view3d::discs_of's (view3d/lens.h); `distance` along the view's axis.
#ifndef PALLADION_DISC
#define PALLADION_DISC
float discOf(float2 lens, float distance) { return lens.x * (1.0 / max(distance, 1e-6) - lens.y); }
#endif
