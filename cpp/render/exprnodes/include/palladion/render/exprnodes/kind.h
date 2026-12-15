// engine.expr_surface (C12 N4's 2D nodes, D15): an ExprIR surface evaluated on the GPU into abi.h's streams, as a
// Data-stage node of its own. A cross-lane contract: N3's expression wiring makes nodes of this kind and its terms enter
// the kind hashes, so a change to it is the coordinator's, never a local edit.
//
//   id engine.expr_surface; stage Data; conversion None; scene form None; no input ports.
//   Parameters, in this order, all value (none is shape):
//     kernel      Hash   the ExprGraph resource, read through the frame context's `resources` by this hash
//     outputs     Hash   BLAKE3-256 of the ordered output indices, u32 little-endian (outputs_hash). The lowering is
//                        found by (kernel, outputs); order is part of it, since the lowering's constants follow it
//     u_samples   U32
//     v_samples   U32
//     domain      F32x4  u_min, u_max, v_min, v_max
//     leaf_count  U32
//     leaf_steps  U32    1 when the leaves are collapsed (every step reads slot 0), else the frame's shutter steps;
//                        any other value is refused by name
//     leaves      Hash   BLAKE3-256 of the leaf block, leaf_steps x leaf_count f32s step-major (leaves_hash): every
//                        byte the evaluation reads is named by a parameter
//   Output: Data, Records, no coverage, no raster; its form expr.streams.v1 (layout.h), sized from u_samples,
//   v_samples and leaf_steps. The product's steps are `leaf_steps`.
//   No ids, identity, reach or entity rule; Reuse::Shared; not stochastic; not frame_cache.
//
// Keys are bitwise: no -0.0 or NaN payload in `domain` or `leaves` is canonicalised, since either can change what the
// evaluation writes. The hash covers neither the model, the material nor the entity; time enters only through the
// leaves, so a surface counts as held only while its leaves repeat. The evaluator is no parameter: Tape and Kernel are
// two identity groups the preset's line chooses between (D18). The derivative stream is no parameter either: it is off
// in production, fixed; the day it can be on, it changes bytes, becomes a parameter, and the kind hash moves.
//
// `register_kind` is called by the registry's composer (the loop or the daemon; a test's harness until then), beside
// N3's registration of today's kinds. cpp/graph never calls it.
#pragma once
#include <cstdint>
#include <span>
#include <string>

#include "palladion/graph/registry.h"
#include "palladion/ir/hash.h"
#include "palladion/scene/description.h"

namespace palladion::render::exprnodes {

inline constexpr char kKind[] = "engine.expr_surface";
inline constexpr char kForm[] = "expr.streams.v1";

/// The parameters' indices, in the declared order.
enum Param : std::uint32_t { kKernel, kOutputs, kUSamples, kVSamples, kDomain, kLeafCount, kLeafSteps, kLeaves };

/// Declares the kind. Throws std::logic_error when the registry refuses it.
void register_kind(graph::Registry& r);

/// Registers expr.streams.v1 when the registry has none; refuses, by a throw, another form under that id.
void ensure_streams_form(graph::Registry& r);

/// BLAKE3-256 of the ordered output indices, each a u32 little-endian.
ir::Hash outputs_hash(std::span<const std::uint32_t> outputs);
/// BLAKE3-256 of a leaf block's f32s, each little-endian, as stored.
ir::Hash leaves_hash(std::span<const float> leaves);

/// A node's values, decoded.
struct Values {
  ir::Hash kernel, outputs;
  std::uint32_t u = 0, v = 0;
  float domain[4] = {0, 0, 0, 0};
  std::uint32_t leaf_count = 0, leaf_steps = 0;
  ir::Hash leaves;
};
Values values_of(std::span<const graph::Value> params);

/// A described kernel draw's node: its parameters, and its leaf block (step-major). `leaf_steps` is 1 when the draw's
/// leaves hold one step (or leaf_count is 0), else params.size() / leaf_count. None of this checks the draw; N1's
/// description is checked where it is written.
struct Described {
  graph::Params params;
  std::span<const float> leaves;
};
Described describe(const scene::Kernel& k);

}  // namespace palladion::render::exprnodes
