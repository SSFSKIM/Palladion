// What a package may state of its light (package.fbs Light, Surface.lines), and what of it is drawn.
#pragma once
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// Each light by its kind's fields and bounds, and which may stand together; each surface's lines. LIGHT_INVALID,
/// SURFACE_LINES_INVALID.
bool check_lights(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// Refuses, by name, what the format holds and no renderer draws yet: NOT_DRAWN_YET. What a renderer learns to draw
/// leaves this list with it, and what the SDK writes unasked never comes before that.
bool check_drawn(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// Refuses a Rectangle whose sides its transform, its parents' included, does not keep at right angles, and a light with a
/// picture that it does more than turn (a scale alike along every axis counts for nothing): LIGHT_INVALID. Looks at
/// instants spread over the scene, and at none where no scale can do it. `package` holds every bake.
bool check_turns(const ir::Container& package, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
