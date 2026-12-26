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
// A step clip of a node with time of its own, or below one (package.fbs Node.shown_frame), runs along that time, frame by
// frame, whatever a frame shows of it: k is a frame of it, and what the step reads outside is as it is then. Another
// domain's step clips are reached at the time where the reader finds them, which may be any frame: each domain's clips run
// whole before those of a domain that can reach them. Where two can reach one another they go frame by frame together, and
// so do a domain's own that it reaches by way of another time, or by what says one (`own_time` by the value of a tracker
// that is stepped): what is not written by then is taken as the frame before shows it, and BAKE_INPUT_UNAVAILABLE where it
// isn't written there either, one of the two running ahead.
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
#include <string>
#include <utility>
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

/// The package's traced StepClips by (order, track, clip): the order groups in the order they
/// run (an external one is plan_external's).
/// Empty for a package with none, which the stage does no work for.
std::vector<StepClipPlan> plan_steps(const schema::ScenePackage& package);

/// What the stage did, for tests (property 3: its cost).
struct StepBakeStats {
  std::uint64_t steps_run = 0;  // evaluation steps run in the frames' scenes the reads share
};

/// The stage on `package`, the package built so far with the springs baked and every StepClip
/// without its bake: one BakedTrackData per StepClip (`step` = a frame's Flicks, `dims` = the
/// property's components, N + 1 samples, no derivatives), sorted by (track, clip). Nothing, with
/// the diagnostics, when it refuses: BAKE_INPUT_UNAVAILABLE for a step clip that takes, at some frame, what
/// a node draws while it changes its shape, where that change's captured outline waits for a step clip's value itself
/// and so has no bake yet (outline_capture.h); STEP_NOT_FINITE for a step clip whose value at a frame is not finite, or whose change
/// from the frame before overflows on a property mixed per component, at its first such frame: a
/// refusal ends the loop at the end of its frame, and each clip refused in that same frame keeps
/// its own diagnostic; BUILD_INTERNAL for a defect. `threads` is accepted for the stage's
/// signature: the loop is sequential, and the bytes do not depend on it.
/// A package's external StepClips are the builder's (plan_external): with `callout`, the stage
/// runs them through it (run_external_steps), and `external`, where given, receives its outcome
/// (Rebuild's moves; a refusal's diagnostics are in `diagnostics`); nothing is returned but for
/// Baked. With no callout, BAKE_INPUT_UNAVAILABLE names the first external clip.
class StepCallout;
struct ExternalOutcome;
std::optional<std::vector<Bake>> bake_steps(const ir::Container& package, unsigned threads,
                                            ir::Diagnostics& diagnostics, StepBakeStats* stats = nullptr,
                                            StepCallout* callout = nullptr, ExternalOutcome* external = nullptr);

/// The loop itself on `evaluator`, created on that package with
/// EvaluatorOptions::defer_missing_bakes and step_stage: the seam the tests drive (a
/// misclassified read through the evaluator's switch, scene_impl.h StepMisread).
std::optional<std::vector<Bake>> run_step_bakes(const SceneEvaluator& evaluator, std::span<const StepClipPlan> plan,
                                                ir::Diagnostics& diagnostics, StepBakeStats* stats = nullptr);

/// For tests (property 2): whether each order group runs its clips in reverse. The same bytes
/// either way.
void set_step_groups_reversed(bool on);

// ---------------------------------------------------------------- the external step
//
// The external form (C3 AD13 under Y; the stage page, section 4): in a scene with an external
// updater every updater is external, and every external StepClip is one group, E. The stage
// does not evaluate their step: at each frame it calls the builder (`StepCallout`), which runs
// the updaters in the release's order over its own working values and answers each due key's
// value. A cut (a frame where a heartbeat piece ends and the next starts: a play boundary) gets
// two callouts, the ending one first, split immediately before the next item's begin (F2); frame
// 0 gets a starting callout only; every other frame of the heartbeat gets one ordinary callout.
// Each read the builder declares or queries is served in one of four states (ReadState), or
// refused by name.

/// A read's state (the stage page's head rule 3; package.fbs ReadState, fixed once shipped).
using ReadState = schema::ReadState;

/// One external StepClip (a piece) as the stage runs it: `plan_external` reads it from the
/// StepClip's `source` and `reads` and the heartbeat Tracker; a test may give one by hand.
struct ExternalClipPlan {
  StepClipPlan clip;               // track, clip, node, property, its order (E), [f0, f1)
  bool marked = false;             // called at j = 0 (dt 0): its reply there is sample 0
  bool entry_calls = false;        // the mark "entry calls before j = 0" (refusal 4); implies marked
  bool heartbeat = false;          // a piece of the compile's heartbeat (its samples (j, 0))
  std::vector<std::pair<std::uint32_t, ReadState>> reads;  // declared (Composition.reads index, state)
};

/// A read named by its record (the payload tables' 15-byte form, decoded): the IR's Read less
/// `captured`, which the state carries.
struct ReadKey {
  std::uint32_t node = 0;
  schema::ReadChannel channel = schema::ReadChannel::Property;
  schema::PropertyId property = schema::PropertyId::Translation;
  std::uint32_t component = 0;
  std::uint32_t frame = 0xFFFFFFFFu;
  friend bool operator==(const ReadKey&, const ReadKey&) = default;
};

/// One callout (the payload tables' "call", in-process form).
struct StepRequest {
  enum class Kind : std::uint8_t { Ordinary, Ending, Starting };
  std::int64_t frame = 0;
  Kind kind = Kind::Ordinary;
  struct Due {
    std::uint32_t track = 0, clip = 0;
    std::int64_t j = 0, n = 0;  // its call count and its length, frames
    bool marked = false, entry_calls = false, heartbeat = false;
    bool has_start = false;     // a starting piece's (j = 0), or an unmarked piece's first call (j = 1)
    std::vector<double> start;  // its start value (start_of), on the absolute layer
  };
  std::vector<Due> due;  // by (track, clip)
  struct Value {
    std::uint32_t read = 0;  // Composition.reads index
    ReadState state = ReadState::Shown;
    double value = 0;
  };
  std::vector<Value> reads;  // the due pieces' declared reads, by (read, state)
};

/// The builder's answer: a closed set.
struct StepReply {
  enum class Kind : std::uint8_t { Writes, Rebuild, Refusal };
  Kind kind = Kind::Writes;
  std::vector<std::vector<double>> values;  // Writes: each due key's value, by position
  std::vector<std::uint8_t> moves;          // Rebuild: the moves, as data the stage passes on
  std::string code, text;                   // Refusal: its diagnostic code and message
};

/// A read the builder meets during a call: served under the same rules as a declared read, in
/// its state as it stood when the call opened. Nothing when refused (the stage records why and
/// fails the build once the call returns).
class StepQuery {
 public:
  virtual ~StepQuery() = default;
  virtual std::optional<double> query(const ReadKey& read, ReadState state) = 0;
};

/// The builder, as the stage calls it (the jobs layer's adapter over the session's wire, a
/// replay of recorded writes, or a test's fake).
class StepCallout {
 public:
  virtual ~StepCallout() = default;
  virtual StepReply call(const StepRequest& request, StepQuery& query) = 0;
};

/// What the external stage ended with. Only `Baked` carries bakes: nothing is committed
/// otherwise (the stage page, section 1, item 12).
struct ExternalOutcome {
  enum class Kind : std::uint8_t { Baked, Refused, Rebuild };
  Kind kind = Kind::Refused;
  std::vector<Bake> bakes;          // Baked: one per external StepClip, by (track, clip)
  std::vector<std::uint8_t> moves;  // Rebuild: the reply's moves
  struct Query {
    std::int64_t frame = 0;
    StepRequest::Kind kind = StepRequest::Kind::Ordinary;
    ReadKey read;
    ReadState state = ReadState::Shown;
    double value = 0;
  };
  std::vector<Query> queries;  // every query served, with its tag, beside the writes
};

/// The external pieces of a solved package (every StepClip whose `source` is not Traced), by
/// (track, clip): External unmarked, Marked marked, MarkedWithEntryCalls marked with its entry
/// calls; a piece on the heartbeat Tracker flagged. plan_steps holds the traced ones only.
std::vector<ExternalClipPlan> plan_external(const schema::ScenePackage& package);

/// The external stage on `evaluator` (created with EvaluatorOptions::defer_missing_bakes and
/// step_stage), the pieces `plan` names (sorted by (track, clip) or not; every external clip
/// of the scene, the heartbeat's included), calling `callout`. Refusals are diagnostics.
ExternalOutcome run_external_steps(const SceneEvaluator& evaluator, std::span<const ExternalClipPlan> plan,
                                   StepCallout& callout, ir::Diagnostics& diagnostics,
                                   StepBakeStats* stats = nullptr);

/// BAKE_INPUT_UNAVAILABLE for a Spring whose track reads a node that is stepped by a StepClip,
/// or that depends on one, at any instant (reads.h NodeReach): springs are baked before step
/// clips. The build's validation stage (ir::validate_stage). True when there is none.
bool check_springs_before_steps(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
