// What a kernel has of a frame's draws to know which thing a ray met, and of what material (shaders/view3d/met.slang): the words at
// its MET_THINGS, and the rows' products at its MET_ROWS, where the looks are that copies have of their own.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/eval/tables.h"
#include "palladion/graph/graph.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::rays::met {

/// The most bytes of the words.
std::size_t bytes(const view3d::FrameData& view);
/// The words, for a kernel that asks rays of `scene`. `frame`: a recording's (regions::FrameContext).
std::vector<std::uint32_t> things(const void* frame, const view3d::FrameData& view, const Casters& scene);
/// A node of engine.rows for each work that has something of copies' looks, in the order that the words number them; and
/// after them, where copies have forms of their own, or may be coarser than their mesh, the words that say so (graph::copy_words),
/// and each distinct field layout, whose matrices take a hit's corners to that field's space.
std::vector<graph::Input> add_looks(graph::GraphBuilder& b, const Casters& scene);

}  // namespace palladion::render::rays::met
