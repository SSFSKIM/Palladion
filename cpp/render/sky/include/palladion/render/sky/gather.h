// All the light that comes to a view's places other than from their lamps, by a few rays each (shaders/view3d/gather.slang): what the
// nearest thing on a way sends, lit as the eye would see it from there with its shadows, and past all things the sky. One of the makers
// of view3d/arrived.h's form, and what a view's pixels then have of it.
#pragma once
#include <cstdint>
#include <string>

#include "palladion/graph/registry.h"

namespace palladion::render::sky {

/// In view3d::kArrivedForm, of cells of 4 x 4 pixels, or 8 x 8 where a picture is higher than 1620. Inputs: engine.sky_mirror's, but its last two.
inline constexpr char kGather[] = "engine.arrived_near";
/// In view3d::kArrivedSeenForm, for engine.lit3d. The same inputs, and that product.
inline constexpr char kArrivedSeen[] = "engine.arrived_seen";
/// What those about a place have found, joined to its own, of places that another maker found (traced::kLightArrived). The same inputs, and that product.
inline constexpr char kArrivedJoined[] = "engine.arrived_joined";
/// `first`: rays of a place; `joins`: whether a place takes what those about it have found.
struct GatherQuality {
  std::uint32_t first;
  bool joins;
};
/// A film's; the most, for a still; the least; and the first two without what their neighbours know.
inline constexpr GatherQuality kGatherQualities[] = {{64, true}, {256, true}, {16, true}, {64, false}, {256, false}, {1024, false}};
std::string gather_group(const GatherQuality&);  // "64", "64.alone"
std::uint32_t gather_cell(std::uint32_t height);

/// After register_sky. A preset has it by naming a group for kGather: none does of itself.
void register_gather(graph::Registry&);
/// For a package that has shaders of surfaces, after materials::add_materials.
void add_gather_materials(graph::Registry&);

}  // namespace palladion::render::sky
