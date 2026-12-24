// What bloom and halation start from in a frame with 3D (loop/finish.h, "the small picture"), until the step that composes the
// frame writes it: engine.finish.source3d reads one view of the frame, and the overlay over it, as the composite reads them, and
// gives its light the look of a screen 100 times as bright (shaders/common/palladion/look_light.slang). The composite's own
// picture ends at white, where a lamp and paper are one.
//
// Inputs, each but the overlay in one of two ways: the view as the composite has it; or a view with a margin, of a frame that
// moves (engine.lit3d.wide's product, and engine.shutter.glass's over it where there is one). And the overlay, or none.
// Parameters: the level above which light glows, the exposure, and the look as graph::look_param has it.
//
// Known: a frame that moves glows as at one instant of its shutter, the middle one or that of the first of its two views. So the
// glow of a fast lamp is not drawn out with it.
#pragma once
#include <optional>

#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/loop/finish.h"

namespace palladion::render::view3d {

inline constexpr char kGlowLight[] = "engine.finish.source3d";

/// After loop::register_finish, register_shutter_lookup's forms where a registry has them, and the engine's forms.
void register_glow_light(graph::Registry&);
/// The node, of `seen`, for `finish`'s level and exposure.
graph::NodeRef add_glow_light(graph::GraphBuilder&, const graph::Seen& seen, const loop::Finish& finish, schema::Look look);

}  // namespace palladion::render::view3d
