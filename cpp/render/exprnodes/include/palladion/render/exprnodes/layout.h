// The form `expr.streams.v1` (C12 N4's 2D nodes, D16): how engine.expr_surface's product holds abi.h's output buffer,
// region by region over all steps: A (the draw stream, abi::kDrawStride bytes a sample) for every step, then F, I and S,
// each for every step but I, the triangles, which are the same at every step and are there once: a corner's number is of a step's own
// draw stream, and a triangle that has a corner without a place at any step is left out at them all (abi.h, kJobMode); region B (the derivative stream) never in production (D15), and at its place, after A, only
// where a harness fixture asks for it. One byte component of 4-byte records: every word is a uint32, floats as their
// bits. A group's product holds its surfaces' streams one after another (groups.h): each is laid out as this header
// says, from the surface's own offset on.
//
// A surface that is folded (scene::Kernel::folds; abi.h, "A fold") has regions A and F again for each side that a corner can
// lie on, after its own ones, each over all steps. So a corner of a side is numbered from the same step's draw stream as every
// other, side k's corner i as k side_corners() + i, which is the same number at every step, and what reads the streams through
// their indices knows of no sides. Its folds may move from step to step, and with them which cell has which corners, so it has I
// for every step.
//
// This header is the layout's one statement for every consumer (engine.view3d's list port, the harnesses): it depends
// on abi.h's constants alone, neither on prepass.h nor on cpp/rhi, and on no GPU. A consumer binds the product as a read
// at the vertex stage and keeps the draw ids, the primitive ids and the cell order (abi.h's grid, cells and triangles).
#pragma once
#include <algorithm>
#include <cstdint>

#include "palladion/render/expr/abi.h"

namespace palladion::render::exprnodes {

struct StreamsLayout {
  std::uint32_t steps = 0;       // the surface's: its leaves' (groups.h, leaf_steps)
  std::uint32_t count = 0;       // samples per step: u_samples x v_samples
  std::uint32_t cells = 0;       // grid cells per step, two triangles each: (u - 1)(v - 1)
  std::uint32_t seam_words = 0;  // seam words per step (abi.h S): ceil((u + v) / 64) where there are cells, else 0
  bool derivatives = false;      // region B present (a harness fixture only; never in production)
  std::uint32_t folds = 0;       // the ways that it is folded across: 1 along u, 2 along v

  /// How many sides a corner has beside a fold, each with a normal of its own: before it and after it, along each such way.
  std::uint32_t sides() const { return folds == 3 ? 4 : folds ? 2 : 0; }
  /// From a corner's number to that of the same one on its first side, and from side to side.
  std::uint32_t side_corners() const { return steps * count; }
  /// How many corners a step's indices may name, from its draw stream on.
  std::uint32_t reach() const { return sides() * side_corners() + count; }

  static constexpr std::uint64_t kWord = 4;

  /// Bytes from the surface's start: step s's draw stream (P.xyz, N.xyz per sample, abi::kDrawStride bytes each).
  std::uint64_t draw_offset(std::uint32_t s) const { return kWord * (std::uint64_t(s) * count * expr::abi::kStreamFloats); }
  /// Every step's draw stream, those of the sides among them.
  std::uint64_t draw_bytes() const { return draw_offset((1 + sides()) * steps); }
  /// Step s's derivative stream (dP/du, dP/dv per sample); only where `derivatives`.
  std::uint64_t derivative_offset(std::uint32_t s) const {
    return draw_bytes() + draw_offset(s);
  }
  /// Step s's flag words, one per sample.
  std::uint64_t flags_offset(std::uint32_t s) const {
    return draw_bytes() + (derivatives ? draw_offset(steps) : 0) + kWord * std::uint64_t(s) * count;
  }
  /// Whether one index stream is all steps'. The fix-up pass's threads of the first step then read every step's flags, which it is
  /// charged for as a constant (cost.h): not of more steps than a shutter has.
  bool shares_indices() const { return !folds && steps <= 64; }
  std::uint32_t index_streams() const { return shares_indices() ? std::min(steps, 1u) : steps; }
  /// Step s's index stream: abi::kCellIndices uint32 indices per cell, into the step's draw stream.
  std::uint64_t index_offset(std::uint32_t s) const {
    return flags_offset((1 + sides()) * steps) + kWord * std::uint64_t(shares_indices() ? 0 : s) * cells * expr::abi::kCellIndices;
  }
  /// Step s's seam words (the pre-pass's own: no reader of the streams reads them).
  std::uint64_t seam_offset(std::uint32_t s) const { return index_offset(0) + index_bytes() + kWord * std::uint64_t(s) * seam_words; }
  /// The surface's bytes.
  std::uint64_t bytes() const { return seam_offset(steps); }
  /// Region ends, for a reader that compares region by region.
  std::uint64_t flags_bytes() const { return index_offset(0) - flags_offset(0); }
  std::uint64_t index_bytes() const { return kWord * std::uint64_t(index_streams()) * cells * expr::abi::kCellIndices; }
  std::uint64_t seam_bytes() const { return seam_offset(steps) - seam_offset(0); }

  bool operator==(const StreamsLayout&) const = default;
};

/// The layout of a surface's grid of u x v samples (u, v >= 2) over `steps` steps. An empty grid (u v = 0) has no
/// product: engine.expr_surface has no node for it.
constexpr StreamsLayout streams_layout(std::uint32_t u, std::uint32_t v, std::uint32_t steps, bool derivatives = false, std::uint32_t folds = 0) {
  StreamsLayout l;
  l.steps = steps;
  l.count = u * v;
  const bool grid = u >= 2 && v >= 2;
  l.cells = grid ? (u - 1) * (v - 1) : 0;
  l.seam_words = l.cells != 0 ? (u + v + expr::abi::kGroupSize - 1) / expr::abi::kGroupSize : 0;
  l.derivatives = derivatives;
  l.folds = l.cells != 0 ? folds : 0;
  return l;
}

}  // namespace palladion::render::exprnodes
