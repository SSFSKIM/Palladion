// A picture (picture.h) at one point, by the definition alone and with nothing of overlay.h's: a fill by
// where a ray meets its curves, a stroke by the feet of the normals from the point to its centre line,
// colours by their own arithmetic. Slow, and there to judge the renderer by area.
#pragma once
#include "palladion/reference/picture.h"

namespace palladion::reference {

bool covers(const Region& region, P2 p);
Rgba at_point(const Picture& picture, P2 p, bool on_background);

}  // namespace palladion::reference
