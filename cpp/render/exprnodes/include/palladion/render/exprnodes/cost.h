// The bound on one dispatch for the expression passes (C12 N4's 2D nodes, D21; the design's 4.6).
//
// The logical dispatch is abi.h's, unchanged: threads (64, 1, 1), groups (ceil(count / 64), steps, 1); the seam's two
// dispatches run over (ceil((u + v) / 64), steps). A pass is cut along one axis whose unit is one workgroup of one step,
// numbered step-major: the evaluate pass's units are the main groups of each step (groups x steps); the fix-up and flags
// passes' are each step's main groups then its seam groups ((groups + seam groups) x steps), since each of those passes
// holds a seam dispatch beside its main one. The finest chunk is one unit. In the fused form (Form::Fused, the default)
// a chunk [begin, end) is one dispatch on every pass: min(units, kFold) x ceil(units / kFold) workgroups, each of which
// derives its unit, and from it its step, its group and whether that group is main or seam (kernels.h ExprPush,
// fused_dispatch); the main and seam bodies of one pass touch no word the other writes (prepass.cpp), so one dispatch
// may hold both. In the separate form (today's four fix-up and flags pipelines, the comparison arm until the re-sit's
// interleaved pair is read) a fix-up or flags chunk is recorded as the few sub-rectangles of the main and seam grids it
// covers (rects: inside one step one per grid; across steps a tail, whole steps, a head), each a dispatch whose pushed
// block carries a sample base, a step base and a group base. Either way every invocation reads and writes the words of
// the uncut dispatch; chunks hold whole workgroups, so the seam's per-group combine is unchanged, and the layer leaves
// the dispatches of one pass unordered as it leaves the threads of one dispatch: no cut changes a byte.
//
// The cost (N3's Cost, exec.h) is a fixed term per dispatch, a term per unit, and the evaluate pass's term per
// sample-operation (its lowered operation count, loop trips included, as a work count whose worst unit is 64 samples'
// operations). A chunk records exactly kDispatches[pass] dispatches (fused; up to kSeparateDispatches separate). The coefficients are one table, a row per device
// class and evaluator (coefficients()); apple_tile's rows are provisional figures scaled from today's Prepass record
// until the mini's sweep fits an upper envelope over them (cost.cpp says how each was derived).
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "palladion/gpu/device_class.h"
#include "palladion/graph/exec.h"
#include "palladion/render/exprnodes/layout.h"

namespace palladion::render::exprnodes {

/// engine.expr_surface's two evaluators, two identity groups (node.h).
enum class Evaluator : std::uint8_t { Tape, Kernel };

/// The three passes, in order.
enum class Pass : std::uint8_t { Evaluate, Fixup, Flags };

inline constexpr char kGroups[] = "expr.groups";            // the evaluate pass's axis: main groups x steps
inline constexpr char kGroupsSeam[] = "expr.groups_seam";   // the fix-up and flags passes': (main + seam groups) x steps
inline constexpr char kEvaluations[] = "expr.evaluations";  // samples x the evaluator's operations a sample
// The seam copy's scan (exprSeamCopy): each of a step's u + v copy threads ORs every seam word of its step, so a seam
// group of the flags pass reads 64 x seam words; a long, narrow grid has many.
inline constexpr char kSeamScan[] = "expr.seam_scan";
// The deepest thread's work (the evaluate pass): a dispatch lasts at least as long as its deepest thread, whatever its
// unit count, so each dispatch is charged the surface's operations once at every chunk size (total = worst = the
// evaluator's operations a sample, Count::per_dispatch: once where one dispatch is held to the bound, Cost::dispatches
// times in totals). Priced at Coefficients::latency_fs.
inline constexpr char kDepth[] = "expr.depth_operations";

/// How fix-up and flags are recorded (the evaluate pass is fused in both): Fused, one dispatch a chunk (production);
/// Separate, today's main and seam pipelines over a chunk's rectangles (a test and sweep arm).
enum class Form : std::uint8_t { Fused, Separate };

/// The dispatches one chunk of each pass records, fused: exactly one.
inline constexpr std::uint32_t kDispatches[3] = {1, 1, 1};
/// The most one chunk records in the separate form (rects): fix-up's and flags' main and seam grids, as a partial first
/// step, a run of whole steps and a partial last step, three each.
inline constexpr std::uint32_t kSeparateDispatches[3] = {1, 6, 6};
/// The dispatches a chunk of pass `p` declares in form `f`.
constexpr std::uint32_t dispatches_of(Pass p, Form f) {
  return f == Form::Fused ? kDispatches[int(p)] : kSeparateDispatches[int(p)];
}

/// A row of coefficients, femtoseconds (graph::Cost::Fs, N3's terms): only a summed dispatch or chunk is ceiled to whole
/// picoseconds (PassCut::at, single), so a fitted figure keeps its own value below a picosecond.
struct Coefficients {
  using Provenance = graph::Cost::Provenance;
  using Fs = graph::Cost::Fs;
  Fs dispatch_fs[3];  // fixed, per dispatch, by Pass
  Fs group_fs[3];     // per unit (one workgroup of one step), by Pass
  Fs operation_fs;    // per sample-operation of the evaluate pass (kEvaluations)
  Fs scan_fs;         // per seam word a copy thread reads, in the flags pass (kSeamScan)
  Fs latency_fs;      // per operation of the deepest thread, once a dispatch (kDepth)
  Provenance provenance[3] = {Provenance::Provisional, Provenance::Provisional, Provenance::Provisional};  // by Pass
  const char* name = "";  // a fixture row's name, printed where it is used ("" for the table's)
  bool operator==(const Coefficients&) const = default;
};

/// The one table of coefficients, a row per device class and evaluator (cost.cpp holds each figure's derivation). Today
/// every row is provisional_coefficients(ev): no sitting has calibrated the fused form.
Coefficients coefficients(gpu::DeviceClass cls, Evaluator ev);
/// Sitting 20261216-125436's apple_tile fix-up and flags figures (cost.cpp): measured on the separate kernels, withdrawn
/// as Calibrated rows and priced nowhere in production; the record the consumer comparison and the plan-charge check
/// read. Its fix-up and flags provenance is Calibrated, as the sitting's refit made it.
Coefficients sitting_125436_rows(Evaluator ev);
/// The provisional row every class held before any sitting calibrated one (cost.cpp): what coefficients() gives where
/// no pass of the class and evaluator is calibrated; the consumer comparison's old side.
Coefficients provisional_coefficients(Evaluator ev);

/// A fixture row (test-only) under which every pass's chunks hold exactly its finest unit when dispatch_ns is
/// `bound_ns`: one unit is estimated at just over half the bound.
Coefficients finest_fixture(std::uint64_t bound_ns);

/// The pass's declared cost and axis (the fragment's: a function of the shape, the class and the form).
graph::Cost cost_of(Pass p, const Coefficients& c, Form f = Form::Fused);
graph::CutAxis axis_of(Pass p);
/// The work counts of a node of `layout` whose evaluator runs `operations` operations a sample (Sizes::counts:
/// Surface::operations under Kernel, Surface::tape_operations under Tape). Every product saturates.
std::vector<graph::Count> counts_of(const StreamsLayout& layout, std::uint64_t operations);
/// N3's estimate of a chunk of `e` units of pass `p`, every dispatch of its record call (instance.cpp's PassCut::at:
/// the fixed term and each per-dispatch count Cost::dispatches times): the totals' figure, PassSite::estimate_ps.
std::uint64_t estimate_ps(Pass p, const Coefficients& c, const std::vector<graph::Count>& counts,
                          const StreamsLayout& layout, std::uint64_t e, Form f = Form::Fused);
/// N3's estimate of one dispatch of such a chunk (PassCut::single: the fixed term and each count once): the figure the
/// dispatch bound holds to dispatch_ns.
std::uint64_t single_ps(Pass p, const Coefficients& c, const std::vector<graph::Count>& counts,
                        const StreamsLayout& layout, std::uint64_t e);

/// A chunk's one dispatch in the fused form: its units [begin, end) on the pass's axis, the units a step (n) and the
/// main ones (g), and the workgroups dispatched (x by y, kFold wide once a chunk holds more units than that).
struct FusedDispatch {
  std::uint32_t begin = 0, end = 0, units_a_step = 0, main_units = 0;
  std::uint32_t x = 0, y = 0;
  bool operator==(const FusedDispatch&) const = default;
};
/// The dispatch of chunk [begin, end) of pass `p`.
FusedDispatch fused_dispatch(Pass p, const StreamsLayout& layout, std::uint64_t begin, std::uint64_t end);

/// One dispatch of the separate form: a rectangle of a logical grid. `seam`: of the pass's seam dispatch, else of its
/// main one.
struct Rect {
  bool seam = false;
  std::uint32_t group = 0, groups = 0;  // x: the first group and the count
  std::uint32_t step = 0, steps = 0;    // y
  bool operator==(const Rect&) const = default;
};

/// The rectangles a chunk [begin, end) of pass `p`'s axis covers in the separate form, main ones first, in order.
std::vector<Rect> rects(Pass p, const StreamsLayout& layout, std::uint64_t begin, std::uint64_t end);
/// The axis's extent for pass `p`.
std::uint64_t extent(Pass p, const StreamsLayout& layout);

}  // namespace palladion::render::exprnodes
