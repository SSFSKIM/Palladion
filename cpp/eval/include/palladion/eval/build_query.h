// Build-only reads. Nothing here is a package field or a playback operation.
//
// Identity: jobs.fbs's 15-byte read record, the tag, and, iff the tag is
// "selected", this selector. Little endian, all numbers u32 except as marked:
//
//   version:u8 = 1, cut
//   cut     := starts, count, count bindings
//   starts  := count, count (track, clip) pairs in strictly increasing order
//   binding := leaf, kind:u8, suffix:
//      0 Base      (no suffix): live base or world/box reduction at k;
//                  bind its expression inputs recursively
//      1 Capture   (track, clip), starts: materialised capture at k, including
//                  those starts; (~0,~0) for the base or a box/world reduction
//      2 Sample    (track, clip), j:u64: as shown at start+j, inside the span
//      3 End       (track, clip): the held end (never a released clip's)
//      4 Recorded  (track, clip) as Capture, frame:u64, cut: the producing
//                  frame (<= the consumer frame) and that expression's own
//                  inputs. No nested root 0: the parent names the producer.
//                  No bindings means capture at that frame; when that is
//                  the consumer frame use Capture instead. Up to 32 levels.
//
// No bindings: capture with exactly the listed positive starts at k admitted,
// including in same-instant captures, always excluding the reader. For none
// or all, use "capture" or "shown". Otherwise bind exactly the live leaves
// reached, in increasing order: root 0, Composition.reads index + 1 thereafter.
// Materialised operands take their own inputs at the producing cut. A different
// absolute writer strictly between that cut and k supersedes the version;
// a write at k need not have run yet.
#pragma once
#include <array>
#include <memory>
#include <variant>

#include "palladion/eval/step_bake.h"

namespace palladion::eval {

inline constexpr std::size_t kReadRecordSize = 15;
using ReadRecord = std::array<std::uint8_t, kReadRecordSize>;
ReadRecord encode_read(const ReadKey& read);
std::variant<ReadKey, std::string> decode_read(std::span<const std::uint8_t> record,
                                               const schema::Composition& composition);
std::optional<ReadState> declared_state(std::string_view tag);
std::optional<std::string> selector_mismatch(std::string_view tag, QuerySelector selector);

/// One per batch, on one thread. Shares the prepared evaluator's graph and
/// borrows its published samples. The evaluator must outlive the batch.
/// Each call opens a fresh identity set (the tool supplies call numbers).
class BuildQueries {
 public:
  explicit BuildQueries(const SceneEvaluator& evaluator);
  ~BuildQueries();
  void open_call();
  std::optional<double> query(std::int64_t k, const ReadKey& read, std::string_view tag, QuerySelector selector,
                              ir::Diagnostics& diagnostics);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace palladion::eval
