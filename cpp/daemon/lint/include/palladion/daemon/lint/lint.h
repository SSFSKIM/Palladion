// Lint and the layout dump (C1 FD14, gate K9.b; owner K9, then C8): both read the evaluated
// scene (EvaluatedScene, view-independent, float64), never pixels.
//
// - lint: the build's own diagnostics travel with the build; this adds the swept checks. One
//   is built in C1, OFF_FRAME, to prove the path from EvaluatedScene to a finding with its node,
//   file:line and time range: a visible, non-transparent Screen node with geometry whose bounds
//   lie wholly outside the frame, over each maximal run of frames where that holds.
// - the layout dump `palladion.layout/0`: per timestamp, per node, its entity (the one a frame's
//   entity buffer holds for it, SceneEvaluator::entity), NodeId, file:line, world bounds, declared visibility, paint order (z_index, then paint_rank, then node order)
//   and opacity, as JSON; and `layout`, every layout box the build baked (node, pose frame,
//   minimum corner, size, origin, baseline, in the container's local coordinates). C8
//   publishes the schema that replaces version 0.
#pragma once
#include <cstdint>
#include <span>
#include <string>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"

namespace palladion::daemon::lint {

/// The swept checks over every frame of the scene, added to `diagnostics`.
void lint(const ir::Container& package, const eval::SceneEvaluator& evaluator, ir::Diagnostics& diagnostics);

/// The layout dump at `frames` (frames of the scene's grid), as one JSON document.
std::string layout_dump(const ir::Container& package, const eval::SceneEvaluator& evaluator,
                        std::span<const std::int64_t> frames);

}  // namespace palladion::daemon::lint
