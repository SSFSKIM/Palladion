// What a package may state of its light (package.fbs Light, Surface.lines), and what of it is drawn.
#pragma once
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// Each light by its kind's fields and bounds, and which may stand together; each surface's lines. LIGHT_INVALID,
/// SURFACE_LINES_INVALID.
bool check_lights(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// Refuses a Rectangle whose sides its transform, its parents' included, does not keep at right angles, and more suns and
/// rectangles that shine at one time than a frame has room for (ir::kMostLamps): LIGHT_INVALID. Looks at instants spread
/// over the scene, and at none where neither can be. `package` holds every bake.
bool check_lamps(const ir::Container& package, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
