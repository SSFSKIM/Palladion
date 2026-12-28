// What bloom, halation and the veil start from in a frame with 3D (loop/finish.h, "the small picture"), until the step that composes the
// frame writes it: engine.finish.source3d reads one view of the frame, and the overlay over it, as the composite reads them, and
// gives its light the look of a screen 100 times as bright (shaders/common/palladion/look_light.slang). The composite's own
// picture ends at white, where a lamp and paper are one.
//
// Inputs: the view as the composite has it, in the middle of the shutter. Or, of a frame drawn from two views (shutter.h), the
// first one, engine.lit3d.wide's; engine.shutter.glass's over it where there is one; and engine.shutter.need's product, by
// whose motion each cell's light is spread over the way that it goes in the shutter. The overlay's light stands still, and that of the
// transparent layer goes the layer's own way. What the air makes of the light (air_over.h) dims that on its way, and what it sends itself stands still, being the whole shutter's; before
// a transparent layer it goes the layer's way. And the overlay, or none. Parameters: the
// level above which light glows, the exposure, whether there is a veil, whose light is as it was before the look, and the look as
// graph::look_param has it.
//
// Known: a frame of plain shutter steps glows as at its middle one, so there the glow of a fast lamp is not drawn out with it.
// A light that the first view shows in part, behind the edge of something or past the widest margin, glows by that part.
#pragma once
#include <optional>

#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/loop/finish.h"

namespace palladion::render::view3d {

inline constexpr char kGlowLight[] = "engine.finish.source3d";

/// After loop::register_finish, register_shutter_lookup's forms where a registry has them, and the engine's forms. `with_cards`: with what draws frames
/// whose cards are read as pictures (ShutterOptions).
void register_glow_light(graph::Registry&, bool with_cards = false);
/// The node, of `seen`, for `finish`'s level and exposure.
graph::NodeRef add_glow_light(graph::GraphBuilder&, const graph::Seen& seen, const loop::Finish& finish, schema::Look look);

}  // namespace palladion::render::view3d
