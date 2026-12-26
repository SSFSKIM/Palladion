// A frame's evaluated 2D overlay as PDL (tests/reference/PDL-FORMAT.md), so that K4's
// exact-area reference (`pld-exact`) renders what the renderer was asked to render (C1 G5;
// FD15's row "the fixture's 2D layer against the exact-area reference"; owner K9).
//
// It reads the FrameSnapshot the evaluator produced and nothing of the renderer: the overlay's
// frame units map to output pixels as snapshot.fbs's ViewSection states (output_width /
// frame_size.x pixels per unit, origin at the centre, +Y up, row 0 at the top). Points are
// mapped to pixels in double precision and narrowed once, so every draw is written in pixel
// units with an identity transform; the canvas is the output size at scale 1.
//
// Fills keep their curves and fill rule: the reference flattens them itself. A stroke is
// expanded to its outline here, by cpp/curve's stroker (PDL carries strokes as fills, with
// flags bit 0 and the original width), at `stroke_tolerance_px`: the stroker is the
// renderer's too, so a stroke's outline is not judged by a comparison against this list, only
// how it is covered and composited. RGB stays in byte codes where exact; a paint needing
// float32 selects PDL v2. The node opacity carries paint alpha times draw opacity, with
// unit alpha on the exported paint. Neither colour nor opacity is snapped to a code.
//
// Refused (std::invalid_argument naming the field): a frame with Tier-1 content (draws or
// cards: the composite over a 3D backdrop is not 2D), a frame with a finish (what it does, and what
// is fixed over it, PDL has not), more than one overlay step (PDL has no shutter), a paint other than solid, a blend mode other than Normal, a background channel that is not exactly the float32
// of an 8-bit code over 255, a channel outside [0, 1], a path resource the
// lookup lacks, a path that does not begin with a move or whose verbs and points disagree, and
// a point of a fill or of a stroke's outline more than 2^24 pixels from the origin (pld-exact
// takes pixel bounds as int).
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"

namespace palladion::daemon::lint {

struct OverlayPdlOptions {
  int width = 0, height = 0;         // the output frame, pixels
  double stroke_tolerance_px = 0.01;  // the stroker's tolerance; a fifth of Tier 0's flattening
};

struct OverlayPdlStats {
  std::size_t fills = 0, strokes = 0, resource_paths = 0, inline_paths = 0, verbs = 0, points = 0;
  double scale = 0;  // pixels per frame unit
};

/// The bytes a snapshot names by hash (SceneEvaluator::resource), or nothing.
using ResourceLookup = std::function<std::optional<std::span<const std::uint8_t>>(const ir::Hash&)>;

/// The overlay of `snapshot` as one PDL frame. Throws std::invalid_argument on a refusal
/// (above), std::range_error when a stroke's outline leaves float's range.
std::vector<std::uint8_t> overlay_pdl(const schema::FrameSnapshot& snapshot, const ResourceLookup& resource,
                                      const OverlayPdlOptions& options, OverlayPdlStats* stats = nullptr);

}  // namespace palladion::daemon::lint
