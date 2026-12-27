// The comparison of the frame program with the present evaluator (C12 N1, the plan's D4 and its
// Acceptance table): every frame's description, turned back into snapshot bytes, against the
// snapshot of a second SceneEvaluator created from the bytes parsed a second time, so nothing
// the frame program does to its own evaluator's caches can reach the oracle; and the two key
// partitions, frames grouped by sections_digest against frames grouped by ir::frame_key, in both
// directions. `pld-scene verify` and N1's tests run it.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/scene/frame_program.h"

namespace palladion::scene {

struct VerifyMode {
  std::string name;
  eval::Shutter shutter;
  /// The frames asked: each once in order, each once shuffled, or as many drawn at random.
  enum class Order { InOrder, Shuffled, Random } order = Order::InOrder;
  bool every_step_varies = false;  // OpenOptions::every_step_varies
  bool shortcut = true;            // reuse the worker's previous description where holds_between says so
  std::uint32_t threads = 1;       // workers, one thread each
  /// How the asked frames are dealt to the workers: a contiguous run each (each worker in the
  /// order asked), one by one in turn, or each to whichever worker asks next (as a pool deals).
  enum class Deal { Blocks, Interleaved, Claimed } deal = Deal::Interleaved;
  std::uint32_t memo_cap = 0;      // entries per memo, 0 for WorkerOptions' default
  bool memos = true;               // false: every memo off
  bool empty_memos = false;        // each worker's memos emptied between its frames
  bool formulas = true;            // WorkerOptions::formulas
  bool all_light = false;          // WorkerOptions::all_light
  std::uint32_t expect = 0;        // a worker is told its next this many frames at a time (Worker::expect)
};

/// The ten runs of `--all-modes` (the plan's Acceptance section): 1 and 8 shutter steps, each in
/// order, shuffled and at random access; 8 steps at random access on 4 threads with every memo
/// capped at one entry; those of 1 step in order and shuffled, and of 8 at random, name their next frames; 1 step with every step treated as varying on 3 threads; 1 step with the
/// repeat-frame shortcut off; 8 steps in order with the memos off. The threaded variants deal the
/// frames in turn, so a run asks every worker the same frames each time.
std::vector<VerifyMode> all_modes();

struct VerifyResult {
  std::string mode;
  std::uint64_t frames = 0;            // frames described (a random access may repeat one)
  std::uint64_t differing = 0;         // frames whose bytes or refusal messages differ
  std::uint64_t refused_one_side = 0;  // refused by one side only
  std::uint64_t refused_both = 0;
  /// Frames production (the oracle) was asked for.
  std::uint64_t oracle_frames = 0;
  std::uint64_t split = 0;   // production key classes whose frames have more than one digest
  /// Such classes whose frames differ by their overlay headers alone, each frame holding a draw in
  /// view (D18: a camera that moves by less than a float32 step of every transform), allowed and
  /// not in ok(); any other is `split`.
  std::uint64_t split_view = 0;
  bool view_group = false;   // a described frame had an overlay header
  /// The composed values compared with production under the bound, and the largest difference
  /// seen over its bound (D18; under 1 when every one is within it).
  std::uint64_t composed_values = 0;
  double largest_composed_ratio = 0;
  std::string largest_composed_at;  // its frame and entity
  std::uint64_t merged = 0;  // digests whose frames have more than one production key
  std::uint64_t shortcut = 0;  // frames given by the repeat-frame shortcut
  /// Frames where OpenedScene::runs and holds_between disagree: whether a frame joins the one before it, and whether
  /// a whole run holds from its first frame to its last.
  std::uint64_t runs_differing = 0;
  std::uint64_t scene_copies = 0, steps_run = 0;  // over every worker
  std::uint64_t records_made = 0, records_kept = 0;
  std::uint64_t own_by_range = 0;  // draws in view written own at exceptional values (WorkerCounts::own_by_range)
  MemoCounts geometry, narrow, cut, lattice;  // over every worker
  std::size_t max_state_bytes = 0;       // the largest worker's
  std::vector<std::string> examples;  // the first few differences, for the reader
  /// What fails the tool: a differing frame, a one-sided refusal, a merge or a run that disagrees. A split is a lost
  /// reuse and never a wrong picture (two digests for one production key, as compose.h allows a composed product to
  /// differ in its last place), so it is counted and printed and does not fail it; the corpus asserts it apart.
  bool ok() const { return differing == 0 && refused_one_side == 0 && merged == 0 && runs_differing == 0; }
};

/// Runs `mode` over frames [first, last) of the package (`last` < 0: the scene's duration, at
/// least frame 0), the frame program opened from one copy of `package`, the oracle from another.
/// Nothing, with the diagnostics, when either side cannot open the package.
std::optional<VerifyResult> verify(std::span<const std::uint8_t> package, const VerifyMode& mode, std::int64_t first,
                                   std::int64_t last, ir::Diagnostics& diagnostics);

/// One line: "<mode>: frames N, differing 0, refused_one_side 0, split 0, merged 0, ...".
std::string summary(const VerifyResult& r);

/// The first two counts of the plan's D8, on a contact sheet: `frames` frames spread evenly over
/// the scene, described by a fresh worker of a scene opened through a SceneCache; then the same
/// package opened again through the same cache and the same frames described by another fresh
/// worker.
struct SheetResult {
  std::uint32_t requested = 0;       // the frames asked for (two may land on one frame of a short scene)
  std::vector<std::int64_t> frames;  // the distinct frames
  std::uint64_t described = 0;       // frames not refused
  std::vector<std::pair<std::int64_t, std::string>> refused;  // per frame refused: its diagnostics
  // (1) What the sheet realized of the resident slots, against what its descriptions reference.
  std::uint64_t realized_draws = 0, realized_paths = 0;
  std::uint64_t referenced_draws = 0, referenced_paths = 0;  // of those realized, referenced
  // (2) The second open: the same opened scene, no evaluator created, nothing realized.
  bool same_scene = false;
  std::uint64_t opened_again = 0, realized_again = 0;
  OpenStages stages;          // the first open's
  double second_verify_ms = 0;  // the full verification the second open still pays
  /// The sheet itself, untimed figure from a steady clock: the first open and the first worker's
  /// descriptions of the frames, nothing of the two counts' audit or the second open.
  double sheet_ms = 0;
  /// Every frame described, and both counts as D8 states them.
  bool ok() const {
    return !frames.empty() && described == frames.size() && realized_draws == referenced_draws &&
           realized_paths == referenced_paths && same_scene && opened_again == 0 && realized_again == 0;
  }
};
/// Nothing, with a SNAPSHOT_INVALID error, for 0 frames or a shutter at fault; nothing, with the
/// opening's diagnostics, for a package that does not open.
std::optional<SheetResult> contact_sheet(std::span<const std::uint8_t> package, std::uint32_t frames,
                                         const eval::Shutter& shutter, ir::Diagnostics& diagnostics);

/// D18's second figure, untimed (C-C): every draw written in view, at every shutter step of the
/// frames asked, taken both ways: production's form, from the node's world, and the composed
/// form, from the header times the placement (composed_affine). Counted per draw: whether K5.d's
/// decision (decide_rebase, on each form's own world and, for a clipped plot, each world's own cut)
/// takes another form; and per float32 value a record writes (a transform's six entries, a stroke's
/// width), whether the two narrowings differ, by one unit in the last place or by more.
struct ViewFormCounts {
  std::uint64_t frames = 0, instants = 0;  // the frames, and the shutter-step instants evaluated
  std::uint64_t draws = 0;  // nodes drawn in view (a fill or a stroke shows, with geometry the writer writes), per instant
  std::uint64_t past_switch_world = 0, past_switch_composed = 0;  // decisions past the switch, each way
  std::uint64_t other_form = 0;  // draws whose decision is another form under the composed world
  std::uint64_t values = 0;      // float32 values compared: six per record written plain, and a width per stroke
  std::uint64_t values_differ = 0;   // of them, those whose two narrowings differ
  std::uint64_t values_at_zero = 0;  // of those, where one is zero or their signs differ (no ulp distance)
  std::uint64_t values_one_ulp = 0;  // of the rest, those one unit in the last place apart
  std::uint64_t largest_ulps = 0;    // the largest distance among the rest
  std::uint64_t not_finite = 0;  // values where either narrowing is not finite (not compared)
};
/// Nothing, with the package's diagnostics, when it does not open; zeros without a view group.
std::optional<ViewFormCounts> view_form_counts(std::span<const std::uint8_t> package, const eval::Shutter& shutter,
                                               std::int64_t first, std::int64_t last, ir::Diagnostics& diagnostics);

}  // namespace palladion::scene
