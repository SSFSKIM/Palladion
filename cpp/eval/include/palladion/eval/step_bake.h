// The step stage (C3 AD13): every StepClip's samples, one per frame, iterated at build and
// baked, so a frame stays a pure function of the package and its time.
//
// A step clip C spans solved frames [f0, f1), N = f1 - f0 >= 1, with samples s_0..s_N at
// frames f0..f1. C advances at frame k for f0 < k <= f1. s_0 is the property's current value
// with the steps at f0 applied (state 2, captures.h): its resolved predecessor's end, else its
// base value. s_j, j = 1..N at k = f0 + j, is C's step at progress j / N, the previous sample,
// the seconds since f0 and the frame period, with its captured reads taken at f0 and each live
// read r taken as follows. W(r, k) is the step clips advancing at k that r's value at frame k
// can depend on (ClipGraph::steps_reached: by reach, over every branch, and by the spans of the
// clips in force; never by a value), in the state a frame shows (S3) for j < N and in the left
// limit (S1) at f1. When every clip of W(r, k) stands earlier than C (a strictly lower
// StepClip.order), r is taken at frame k in that state; otherwise at frame k - 1, as that frame
// shows it. Clips of equal order are one updater's writes: each reads the others at k - 1.
//
// The loop runs frames ascending and, within a frame, order groups ascending; a group's samples
// for frame k are written together once the whole group is computed (its clips run in (track,
// clip) order, which no value depends on). A read at frame k therefore reaches only samples
// already written, and every value the loop reads is the one the finished package gives at
// that whole frame. A read that reaches a sample not yet written is a defect of this stage
// (BUILD_INTERNAL), never another sample in its place. The cost per clip is frames times the
// steps its reads wait for, not the scene: each frame's reads share one scene of that frame,
// whose steps run on demand.
//
// Across hosts: the samples are in the package, so render hosts agree. A build is
// bit-identical across hosts when the step and everything it reads use only correctly
// rounded operations (add, subtract, multiply, divide, sqrt, comparisons, select, floor,
// ceil, abs, min, max, mod), which holds because the build's arithmetic is compiled with
// contraction off (cmake/Palladion.cmake). With the math library's functions two builds may
// differ, and a recurrence amplifies the difference: no claim is made for them.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/bake.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// A StepClip of a solved package, as the stage runs it.
struct StepClipPlan {
  std::uint32_t track = 0, clip = 0, node = 0;
  schema::PropertyId property = schema::PropertyId::Translation;
  std::uint32_t order = 0;     // StepClip.order
  std::int64_t f0 = 0, f1 = 0;  // its solved span, frames
};

/// The package's StepClips by (order, track, clip): the order groups in the order they run.
/// Empty for a package with none, which the stage does no work for.
std::vector<StepClipPlan> plan_steps(const schema::ScenePackage& package);

/// What the stage did, for tests (property 3: its cost).
struct StepBakeStats {
  std::uint64_t steps_run = 0;  // evaluation steps run in the frames' scenes the reads share
};

/// The stage on `package`, the package built so far with the springs baked and every StepClip
/// without its bake: one BakedTrackData per StepClip (`step` = a frame's Flicks, `dims` = the
/// property's components, N + 1 samples, no derivatives), sorted by (track, clip). Nothing, with
/// the diagnostics, when it refuses: BAKE_INPUT_UNAVAILABLE for a step clip on a node that reaches
/// a bake made after this stage (a Morph), or whose step reads such a node, before any step is
/// taken; STEP_NOT_FINITE for a step clip whose value at a frame is not finite, or whose change
/// from the frame before overflows on a property mixed per component, at its first such frame: a
/// refusal ends the loop at the end of its frame, and each clip refused in that same frame keeps
/// its own diagnostic; BUILD_INTERNAL for a defect. `threads` is accepted for the stage's
/// signature: the loop is sequential, and the bytes do not depend on it.
std::optional<std::vector<Bake>> bake_steps(const ir::Container& package, unsigned threads,
                                            ir::Diagnostics& diagnostics, StepBakeStats* stats = nullptr);

/// The loop itself on `evaluator`, created on that package with
/// EvaluatorOptions::defer_missing_bakes and step_stage: the seam the tests drive (a
/// misclassified read through the evaluator's switch, scene_impl.h StepMisread).
std::optional<std::vector<Bake>> run_step_bakes(const SceneEvaluator& evaluator, std::span<const StepClipPlan> plan,
                                                ir::Diagnostics& diagnostics, StepBakeStats* stats = nullptr);

/// For tests (property 2): whether each order group runs its clips in reverse. The same bytes
/// either way.
void set_step_groups_reversed(bool on);

/// BAKE_INPUT_UNAVAILABLE for a Spring whose track reads a node that is stepped by a StepClip,
/// or that depends on one, at any instant (reads.h NodeReach): springs are baked before step
/// clips. The build's validation stage (ir::validate_stage). True when there is none.
bool check_springs_before_steps(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
