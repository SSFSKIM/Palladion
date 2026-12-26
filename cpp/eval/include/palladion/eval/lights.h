// What a package may state of its light (package.fbs Light, Surface.lines), and what of it is drawn.
#pragma once
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// Each light by its kind's fields and bounds, and which may stand together; each surface's lines. LIGHT_INVALID,
/// SURFACE_LINES_INVALID.
bool check_lights(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// Refuses a Rectangle whose sides its transform, its parents' included, does not keep at right angles, a light with a
/// picture that it does more than turn (a scale alike along every axis counts for nothing), and more suns and rectangles
/// that shine at one time than a frame has room for (ir::kMostLamps): LIGHT_INVALID. Looks at instants spread
/// over the scene. `package` holds every bake.
bool check_lamps(const ir::Container& package, ir::Diagnostics& diagnostics);

/// Whether any of it can be, by what the nodes hold alone: a panel or a sky's picture that is skewed or lies below a node with
/// a scale (of a picture its own too), or as many lamps.
bool may_misplace_lamps(const schema::ScenePackage& package);

}  // namespace palladion::eval
