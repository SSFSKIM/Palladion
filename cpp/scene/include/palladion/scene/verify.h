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

namespace palladion::scene {

struct VerifyMode {
  std::string name;
  std::uint32_t steps = 1;  // shutter steps
  enum class Order { InOrder, Shuffled, Random } order = Order::InOrder;
  bool every_step_varies = false;  // OpenOptions::every_step_varies
  bool shortcut = true;            // reuse the previous description where holds_between says so
  std::uint32_t threads = 1;       // workers (one thread until M3)
  std::uint32_t memo_cap = 0;      // entries per memo, 0 for the default (no memo until M3)
  bool memos = true;
};

/// The ten runs of `--all-modes` (the plan's Acceptance section): 1 and 8 shutter steps, each in
/// order, shuffled and at random access; 8 steps at random access on 4 threads with every memo
/// capped at one entry; 1 step with every step treated as varying on 3 threads; 1 step with the
/// repeat-frame shortcut off; 8 steps in order with the memos off. Before M3 the threaded and
/// memo variants run on what exists: one worker, no memo.
std::vector<VerifyMode> all_modes();

struct VerifyResult {
  std::string mode;
  std::uint64_t frames = 0;            // frames described (a random access may repeat one)
  std::uint64_t differing = 0;         // frames whose bytes or refusal messages differ
  std::uint64_t refused_one_side = 0;  // refused by one side only
  std::uint64_t refused_both = 0;
  std::uint64_t split = 0;   // production key classes whose frames have more than one digest
  std::uint64_t merged = 0;  // digests whose frames have more than one production key
  std::uint64_t shortcut = 0;  // frames given by the repeat-frame shortcut
  std::uint64_t scene_copies = 0, steps_run = 0;
  std::size_t max_state_bytes = 0;
  std::vector<std::string> examples;  // the first few differences, for the reader
  bool ok() const { return differing == 0 && refused_one_side == 0 && split == 0 && merged == 0; }
};

/// Runs `mode` over frames [first, last) of the package (`last` < 0: the scene's duration, at
/// least frame 0), the frame program opened from one copy of `package`, the oracle from another,
/// both on the runtime-input values `inputs` (empty: the defaults). Nothing, with the
/// diagnostics, when either side cannot open the package.
std::optional<VerifyResult> verify(std::span<const std::uint8_t> package, const VerifyMode& mode, std::int64_t first,
                                   std::int64_t last, ir::Diagnostics& diagnostics,
                                   std::span<const double> inputs = {});

/// One line: "<mode>: frames N, differing 0, refused_one_side 0, split 0, merged 0, ...".
std::string summary(const VerifyResult& r);

}  // namespace palladion::scene
