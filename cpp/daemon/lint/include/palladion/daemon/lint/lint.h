// Lint and the layout dump (C1 FD14; owner C8): both read the evaluated scene (EvaluatedScene,
// view-independent, float64), never pixels.
//
// - lint: the build's own diagnostics travel with the build; this adds the checks over time. A
//   check is here only when agents looking at frames were seen to miss its defect, or no frame
//   shows it (docs/doperpowers/plans/2026-12-05-p1-c8-lint-review.md has the record). All are
//   warnings, since each can be meant: TEXT_OVERLAP, TEXT_STRUCK and TEXT_PAST_FRAME, contacts
//   that last a second in all, looked for every tenth of a second; JUMPS, an element that stands
//   somewhere else from one frame to the next, looked for at every frame; PLOT_APPROXIMATE, a curve
//   whose sampling did not resolve it, and PLOT_EMPTY, one that has no point, at every frame that draws
//   it or reads its box (one that cannot be drawn is an error: the film ends there); DEAD_AIR, a still picture
//   over a silence; GOES_THROUGH, solids that go through each other (src/through.h); OFF_FRAME and
//   NEVER_SHOWN, what no frame shows. What is never reported, because it is meant: a strike-out, a line
//   behind an opaque backing, an axis with its numerals, a plane's grid, a helper with no paint; nor a
//   contact nobody sees, out of the frame or under a later opaque fill.
// - the layout dump `palladion.layout/1`: per timestamp, per node, its entity (the one a frame's
//   entity buffer holds for it, SceneEvaluator::entity), NodeId, file:line, world bounds, declared visibility, paint order (z_index, then paint_rank, then node order)
//   and opacity, a text's words and how it is painted, as JSON; and `layout`, every layout box the build baked (node, pose frame,
//   minimum corner, size, origin, baseline, in the container's local coordinates).
//   schema/layout-1.schema.json states every field; the job lint-corpus holds real dumps to it.
#pragma once
#include <cstdint>
#include <span>
#include <string>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"

namespace palladion::daemon::lint {

/// The checks over the whole scene, added to `diagnostics`. Runs on a few threads.
void lint(const ir::Container& package, const eval::SceneEvaluator& evaluator, ir::Diagnostics& diagnostics);

/// A frame of a finished video that stands alone (alone.h), of the shot that shows it.
struct AloneFrame {
  std::int64_t frame = 0;  // of the scene
  std::string beside;      // a cut next to it, or the passage it is in: then the scene alone does not say whose it is
  double left = 0, top = 0, right = 1, bottom = 1;  // in parts of the picture
  std::string called;      // how the message names it: a film counts its own frames
};
/// Says of each whose it is, as FRAME_ALONE: what of the scene is otherwise in that frame alone, and where the script makes it;
/// or that nothing is, and the engine is to be looked at.
void whose(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::span<const AloneFrame> frames, ir::Diagnostics& diagnostics);

/// The layout dump at `frames` (frames of the scene's grid), as one JSON document.
std::string layout_dump(const ir::Container& package, const eval::SceneEvaluator& evaluator,
                        std::span<const std::int64_t> frames);

}  // namespace palladion::daemon::lint
