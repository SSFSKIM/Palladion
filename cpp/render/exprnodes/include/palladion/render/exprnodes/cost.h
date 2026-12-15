// The bound on one dispatch for the expression passes (C12 N4's 2D nodes, D21; the design's 4.6).
//
// The logical dispatch is abi.h's, unchanged: threads (64, 1, 1), groups (ceil(count / 64), steps, 1); the seam's two
// dispatches run over (ceil((u + v) / 64), steps). A pass is cut along one axis whose unit is one workgroup of one step,
// numbered step-major: the evaluate pass's units are the main groups of each step (groups x steps); the fix-up and flags
// passes' are each step's main groups then its seam groups ((groups + seam groups) x steps), since each of those passes
// holds a seam dispatch beside its main one. The finest chunk is one unit. A chunk [begin, end) is recorded as the few
// sub-rectangles of the logical grids it covers (inside one step: one per dispatch; across steps: a tail, whole steps, a
// head), each a dispatch whose pushed block carries a sample base, a step base and a group base, which every invocation
// adds to its ids: it reads and writes the words of the uncut dispatch. Chunks hold whole workgroups, so the seam's
// per-group combine is unchanged, and the layer leaves the dispatches of one pass unordered as it leaves the threads of
// one dispatch: no cut changes a byte.
//
// The cost is a fixed term plus a term per unit, the evaluate pass's scaled by its lowered operation count (loop trips
// included), as a work count whose worst unit is 64 samples' operations. The coefficients are per device class and come
// from the mini's sweep; until it has run they are placeholders and nothing relies on them.
//
// `bound` mirrors N3's dispatch-bound row (cc67abf01: exec.h's Cost, CutAxis, Count, Chunk and SizeContext's
// dispatch_bound_ps) with its field names, so that the move to N3's types when that row merges is a deletion of this
// namespace with no translation. Until then the harness forces the finest chunk with its own chunked recording
// (Options::cut).
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "palladion/gpu/device_class.h"
#include "palladion/render/exprnodes/layout.h"

namespace palladion::render::exprnodes {

namespace bound {
struct Cost {
  std::uint64_t fixed_ps = 0;
  std::uint64_t unit_ps = 0;
  std::vector<std::pair<std::string, std::uint64_t>> counts;
  bool operator==(const Cost&) const = default;
};
inline constexpr std::uint64_t kCostMargin = 4;
struct CutAxis {
  std::string extent;
  std::uint32_t finest = 1;
  std::optional<std::uint32_t> combine;
  bool operator==(const CutAxis&) const = default;
};
struct Count {
  std::string name;
  std::uint64_t total = 0;
  std::optional<std::uint64_t> worst;
  bool operator==(const Count&) const = default;
};
struct Chunk {
  std::uint64_t begin = 0, end = 0;
  std::uint32_t index = 0, count = 1;
  bool operator==(const Chunk&) const = default;
};
/// N3's estimate of a chunk of e units (exec.h, Cost): fixed + unit * e + per count, coefficient * min(total, e * per
/// unit), the per-unit figure the count's worst unit, else its average times kCostMargin.
std::uint64_t estimate_ps(const Cost& cost, const std::vector<Count>& counts, std::uint64_t extent, std::uint64_t e);
}  // namespace bound

/// engine.expr_surface's two evaluators, two identity groups (node.h).
enum class Evaluator : std::uint8_t { Tape, Kernel };

/// The three passes, in order.
enum class Pass : std::uint8_t { Evaluate, Fixup, Flags };

inline constexpr char kGroups[] = "expr.groups";            // the evaluate pass's axis: main groups x steps
inline constexpr char kGroupsSeam[] = "expr.groups_seam";   // the fix-up and flags passes': (main + seam groups) x steps
inline constexpr char kEvaluations[] = "expr.evaluations";  // samples x lowered operations (loop trips included)

/// The per-unit and per-operation coefficients, picoseconds.
struct Coefficients {
  std::uint64_t fixed_ps = 0;
  std::uint64_t group_ps[3] = {0, 0, 0};  // per unit, by Pass
  std::uint64_t operation_ps = 0;         // per sample-operation of the evaluate pass
  bool measured = false;                  // false: no timed row has filled this row yet; nothing may rely on it
};

/// The one table of coefficients, a row per device class and evaluator. Every row is unmeasured today (zeros): no
/// timed row has run. The mini's sweep over grid size, steps and operation count, Tape and Kernel each on its own,
/// fills apple_tile's rows before anything relies on the bound; a ruling changes only these values.
Coefficients coefficients(gpu::DeviceClass cls, Evaluator ev);

/// The pass's declared cost and axis (the fragment's: a function of the shape and the class).
bound::Cost cost_of(Pass p, const Coefficients& c);
bound::CutAxis axis_of(Pass p);
/// The work counts of a node of `layout` whose lowering runs `operations` operations a sample (Sizes::counts).
std::vector<bound::Count> counts_of(const StreamsLayout& layout, std::uint64_t operations);

/// One dispatch: a rectangle of a logical grid. `seam`: of the pass's seam dispatch, else of its main one.
struct Rect {
  bool seam = false;
  std::uint32_t group = 0, groups = 0;  // x: the first group and the count
  std::uint32_t step = 0, steps = 0;    // y
  bool operator==(const Rect&) const = default;
};

/// The rectangles a chunk [begin, end) of pass `p`'s axis covers, main ones first, in order.
std::vector<Rect> rects(Pass p, const StreamsLayout& layout, std::uint64_t begin, std::uint64_t end);
/// The axis's extent for pass `p`.
std::uint64_t extent(Pass p, const StreamsLayout& layout);

/// How the harness cuts until N3's lowering does (Options::cut).
enum class Cut : std::uint8_t {
  None,    // one chunk per pass: today's dispatches
  Finest,  // one unit per chunk
  Bound,   // the fewest chunks whose estimates stay within `bound_ps`
};
struct CutPlan {
  std::vector<bound::Chunk> chunks;
  std::string error;  // non-empty: the finest chunk is over the bound, by name
};
CutPlan cut(Pass p, const StreamsLayout& layout, const std::vector<bound::Count>& counts, Cut how,
            const Coefficients& c, std::uint64_t bound_ps);

}  // namespace palladion::render::exprnodes
