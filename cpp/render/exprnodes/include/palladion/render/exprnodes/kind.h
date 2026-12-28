// engine.expr_surface (C12 N4's 2D nodes, D15 and D23): surfaces given as an ExprIR formula, evaluated on the GPU into
// abi.h's streams, as a Data-stage node of its own. A cross-lane contract: its terms enter the kind's hash.
//
//   id engine.expr_surface; stage Data; conversion None; scene form None; no input ports.
//   One node evaluates one group of a frame's surfaces (groups.h). Its one parameter, a value:
//     surfaces    Hash   everything the evaluation reads, bit for bit (group_hash): per surface its kernel, outputs,
//                        grid, domain and leaves over the shutter's steps
//   Output: Data, Records, no coverage, no raster; its form expr.streams.v1 (layout.h), the surfaces' streams one after
//   another where groups.h places them.
//   No ids, identity, reach or entity rule; Reuse::Shared; not stochastic; not frame_cache.
//
// The hash covers neither the model, the material nor the entity; time enters only through the leaves, so the surfaces
// count as held only while all of the group's leaves repeat. The evaluator is no parameter: Tape and Kernel are two
// identity groups the preset's line chooses between (D18). The derivative stream is no parameter either: it is off in
// production, fixed; the day it can be on, it changes bytes, becomes a parameter, and the kind hash moves.
#pragma once
#include "palladion/graph/registry.h"
#include "palladion/render/exprnodes/form.h"

namespace palladion::render::exprnodes {

inline constexpr char kKind[] = "engine.expr_surface";
/// The same for a surface that is cut by the picture (scene::Patches), which is always alone in its node: beside what the other's
/// hash covers, this one's covers its patches. Its samples are placed before they are evaluated, so it has a pass more.
inline constexpr char kPatchesKind[] = "engine.expr_patches";

/// Where the points of a frame's meshes go from where engine.shapes puts them (scene::Shape::bend), by the same evaluators: its
/// input and its output are posed.points.v1, and its parameter what shapes::group_hash says of the group.
inline constexpr char kBend[] = "engine.bend";

/// The same of one mesh that is copied and has several forms (scene::Shape::forms): where its points go in each. Two inputs, the points
/// at rest and, rows.v1, what engine.rows works out of `Shape::told`; its output has form after form (shapes/layout.h).
inline constexpr char kForms[] = "engine.forms";

/// Declares the four kinds. Throws std::logic_error when the registry refuses one.
void register_kind(graph::Registry& r);

}  // namespace palladion::render::exprnodes
