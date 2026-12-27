// The bound on one dispatch for the expression passes (C12 N4's 2D nodes, D21 and D23; the design's 4.6).
//
// A pass is cut along one axis whose unit is one workgroup of 64 threads: for each surface of the node's table in turn
// (frame_data.h), step by step, the evaluate pass's units are the step's main groups, ceil(samples / 64), and the fix-up
// and flags passes' are those and then the step's seam groups, since each of those passes does the seam's work beside its
// own; the bodies of one pass touch no word that another of them writes. A workgroup finds its surface, its step and its
// group from its unit (kernels.h ExprPush), so a chunk is one dispatch however many surfaces it covers, and one for each
// kernel in the evaluate pass of the Kernel evaluator. Chunks hold whole workgroups, and the layer leaves the dispatches
// of one pass unordered as it leaves the threads of one: no cut changes a byte.
//
// The cost (N3's Cost, exec.h) is a fixed term per dispatch, a term per unit, and the evaluate pass's term per
// sample-operation (its lowered operation count, loop trips included, as a work count whose worst unit is 64 samples'
// operations). Every figure is provisional: scaled from today's Prepass record, on the safe side (cost.cpp says how).
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/exprnodes/layout.h"

namespace palladion::render::exprnodes {

/// engine.expr_surface's two evaluators, two identity groups (node.h).
enum class Evaluator : std::uint8_t { Tape, Kernel };

// Of the flags pass are too the folds' (expr_folds.slang), in a dispatch of their own after the others': a unit for each
// main group of a step of a folded surface. The units of the evaluate pass count its sides as surfaces.

/// The three passes, in order; and the one before them that places the samples of a surface cut by the picture (engine.expr_patches).
enum class Pass : std::uint8_t { Evaluate, Fixup, Flags, Place };

inline constexpr char kGroups[] = "expr.groups";            // the evaluate pass's axis: main groups x steps
inline constexpr char kGroupsSeam[] = "expr.groups_seam";   // the fix-up pass's: (main + seam groups) x steps
inline constexpr char kGroupsFolds[] = "expr.groups_folds"; // the flags pass's: those, and then the folded surfaces' main groups x steps
inline constexpr char kEvaluations[] = "expr.evaluations";  // samples x the evaluator's operations a sample
// The seam copy's scan (exprSeamCopy): each of a step's u + v copy threads ORs every seam word of its step, so a seam
// group of the flags pass reads 64 x seam words, and a fold's likewise; a long, narrow grid has many.
inline constexpr char kSeamScan[] = "expr.seam_scan";
// The deepest thread's work (the evaluate pass): a dispatch lasts at least as long as its deepest thread, whatever its
// unit count, so each dispatch is charged the deepest surface's operations once at every chunk size (total = worst = the
// evaluator's operations a sample, Count::per_dispatch). Priced at Coefficients::latency_fs.
inline constexpr char kDepth[] = "expr.depth_operations";

/// A row of coefficients, femtoseconds (graph::Cost::Fs, N3's terms).
struct Coefficients {
  using Fs = graph::Cost::Fs;
  Fs dispatch_fs[4];  // fixed, per dispatch, by Pass
  Fs group_fs[4];     // per unit (one workgroup of one step), by Pass
  Fs operation_fs;    // per sample-operation of the evaluate pass (kEvaluations)
  Fs scan_fs;         // per seam word a copy thread reads, in the flags pass (kSeamScan)
  Fs latency_fs;      // per operation of the deepest thread, once a dispatch (kDepth)
  bool operator==(const Coefficients&) const = default;
};
Coefficients coefficients(Evaluator ev);
/// A fixture row (test-only) under which every pass's chunks hold exactly its finest unit when dispatch_ns is
/// `bound_ns`: one unit is estimated at just over half the bound.
Coefficients finest_fixture(std::uint64_t bound_ns);

/// The pass's declared cost and axis. `dispatches`: the most one chunk records.
graph::Cost cost_of(Pass p, const Coefficients& c, std::uint32_t dispatches = 1);
graph::CutAxis axis_of(Pass p);

/// A surface as the counts see it: its streams, and the operations its evaluator runs a sample (Surface::operations under
/// Kernel, Surface::tape_operations under Tape).
struct Work {
  StreamsLayout layout;
  std::uint64_t operations = 0;
  std::uint32_t side = 0;  // one of a folded surface's sides (layout.h), which is evaluated and no more
};
/// The work counts of a node of these surfaces (Sizes::counts). Every sum and product saturates.
std::vector<graph::Count> counts_of(std::span<const Work> surfaces);

/// A step's main groups, and the units on pass `p`'s axis of a surface or of one of its sides, the folds' not counted.
std::uint64_t main_groups(const StreamsLayout& layout);
std::uint64_t extent(Pass p, const StreamsLayout& layout, std::uint32_t side = 0);
/// The folds' units of the flags pass.
std::uint64_t fold_extent(const StreamsLayout& layout, std::uint32_t side = 0);

}  // namespace palladion::render::exprnodes
