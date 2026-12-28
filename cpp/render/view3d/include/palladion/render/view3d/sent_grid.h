// What a frame's surfaces send on (ir::SentAround), as whatever lights a surface reads it: engine.sent_grid has the card work out the
// places' mean at the knots of one grid, and a pixel or a ray's end takes it from between eight of them (shaders/view3d/sent_light.slang).
// So what a point costs doesn't hang on how many places there are, and all that light a frame read the same numbers.
//
// The grid lies by the places alone, finer about their middle, and what it holds is over the largest of their numbers: neither the camera
// nor the exposure is in it, so that frames of a scene that stands still in still light share one, kept as any product is.
#pragma once
#include <cstdint>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/view3d/sent_places.h"

namespace palladion::render::view3d {

/// One parameter, SentPlaces::hash; no inputs. Its product is one picture (sent_light.slang's kSentSide wide and high), read from anywhere.
/// Of places of which some are for the other sides of thin sheets the second, whose picture has their grid below the others'.
inline constexpr char kSentGrid[] = "engine.sent_grid", kSentGrids[] = "engine.sent_grid.sheets", kSentGridForm[] = "sent_grid.v1";
graph::NodeRef add_sent_grid(graph::GraphBuilder&, const scene::Scene3&, std::uint32_t light);
/// The kind, its form and what makes it: a part of register_lit_kind.
void register_sent_grid(graph::Registry&);

}  // namespace palladion::render::view3d
