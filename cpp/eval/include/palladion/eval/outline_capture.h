// Captured outlines (package.fbs LinearPath.captured, OutlineCapture): what a change of shape goes from and to, taken
// where the two lie at its start and paired into the matrix its node mixes. Owner: C3's V2.
//
// Both ends come into the coordinates of the node that draws the mixture. With W the plane part of that node's transform
// at the interval's start (of OutlineCapture.place's, where given) and V that of an end's node, both in the scene
// (reads.h embedding_of: in the view group's coordinates under it, on a card in its plane), a point q of the end goes to
// inverse(W) (V q - move): the mixture's node, wherever it goes from there, carries the outline as it would its own.
// Where V is W bit for bit and nothing moves, the points are the end's own bits. An end that is the mixture's node's own
// has W for its V, without a word of where that node stands: its points as they are, less inverse(W) of the move alone.
// An end on another card comes through both cards' places in the world, where the two lie in one plane.
//
// A stroke's widths go with their points (PathVerbs.widths, widths_to), an even one's as 1 at each.
//
// A pair is made from two computations of the evaluator (captures.h Memo::Kind::Places, Outline): any evaluator without
// a bake makes the outlines it draws when it first draws them, so an outline may be an end of a later one, before its
// own time is over, and what reads the box of its node is there as soon as the ends are. The build writes each once
// (bake_outlines).
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/container.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// The validation stage, on a wire package and again on a built one. PACKAGE_INVALID: a captured outline that is not an
/// alternate, or is without two ends or an interval of the package; an end that names no node, a node without control
/// points of its own or a drawing the node does not have; a `move` of other than two outputs; a captured read in
/// one; a `place` that is no node, or is in other coordinates than the drawing
/// node; Baked.outlines not sorted, or naming what is no captured outline.
/// MORPH_ENDPOINT: an end that is a StepTrail. (Its case about the camera is validate.cpp check_view_group's.)
bool check_outlines(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

struct OutlineBaked {
  std::uint32_t node = 0, alternate = 0;
  std::vector<std::uint8_t> verbs, data;  // a PathVerbs and a LinearData FlatBuffer
};
/// Makes the captured outlines of `package` that have no bake: the package built so far and closed, solved, resolved,
/// its springs baked. Those that take nothing of a step clip or a trail (ClipGraph::outlines_after_steps); with `all`,
/// every one, after the step clips' bakes. By node and alternate. Nothing, with the diagnostics, when the package does
/// not evaluate or an outline can't be made: an end without control points, or a drawing node or a way between two cards
/// that no point comes back through (PACKAGE_INVALID); an end drawn in a plane the drawing node is not (MORPH_ENDPOINT);
/// a curve that is not resolved (PLOT_UNRESOLVED) or has a partial trim under a warp (PLOT_TRIM_UNDER_WARP).
std::optional<std::vector<OutlineBaked>> bake_outlines(const ir::Container& package, bool all, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
