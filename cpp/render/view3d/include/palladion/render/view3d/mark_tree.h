#pragma once
// Which of many marks on a surface may reach a place: a tree of the boxes round them, so that a pixel or a ray costs what lies where it
// falls, whatever else lies on the surface (shaders/view3d/mark_tree.slang asks it).
#include <cstddef>
#include <cstdint>
#include <span>

#include "palladion/scene/description.h"

namespace palladion::render::view3d {
/// Up to so many are asked one after another. The same numbers either way; a test or a measurement sets it.
inline std::uint32_t marks_in_turn = 8;

/// The bytes that a tree of these takes, in whole abi::SurfaceImages; 0: they are asked in turn. It follows from how many
/// there are of which sort and from no place, so it is the same at each step.
std::size_t mark_tree_bytes(std::span<const scene::DrawMark* const>);
/// `at` a step, their numbers those in the span. `box`: round the surface in its own space, lowest corner first, or null.
void put_mark_tree(std::span<const scene::DrawMark* const>, const double* box, const scene::Vec3d& origin, std::size_t step, std::byte* to);
}  // namespace palladion::render::view3d
