// Build-only reads. Nothing here is a package field or a playback operation.
//
// Identity: jobs.fbs's 15-byte read record, the tag, and, iff the tag is
// "selected", this selector. Little endian, all numbers u32 except as marked:
//
//   version:u8 = 2, cut
//   cut     := starts, count, count bindings (strictly increasing track ids)
//   starts  := count, count (track, clip) pairs in strictly increasing order
//   binding := track, kind:u8, suffix:
//      0 Base      (no suffix): evaluate this track live at each use
//      1 Capture   clip, starts: materialised capture at the cut's frame
//      2 Sample    clip, j:u64: as shown at start+j, inside the span
//      3 End       clip: the held end (never a released clip's)
//      4 Recorded  clip, frame:u64, cut: the producing frame and input
//                  versions. Empty nested bindings mean capture there;
//                  at the enclosing frame with no inputs use Capture.
//                  At most 32 nested Recorded bindings.
//   clip = ~0 for Capture or Recorded with no absolute producer.
//
// No bindings: a uniform capture with exactly the listed positive starts
// admitted (for none or all use "capture" or "shown"). Otherwise name each
// input track in Composition.tracks once, including the queried property
// itself when tracked. There is no root id. An input before its first clip
// takes the base implicitly: an explicit binding for it alone is invalid.
// The input set follows read_sources (including frame-relative placement,
// curve stretch and warp placement), live expressions, and Start/Capture
// inputs. When PathChoice lands, a slot's box must include its Choice here
// through the evaluator's read_sources rule.
//
// Base sees the active clips at each consumption: at k for a live use and
// at the capture's own preactivation instant for a captured use. An explicit
// version must be available at every use. If a track is needed at different
// versions, scope a use separately by placing a Recorded binding on its
// consuming track; that producer is already selected, not a nested input.
// A different absolute write between production and use supersedes the
// version. At the same frame a restore follows a positive clip's End, but
// a write at the consuming frame need not have run yet.
//
// Uniform equivalents are not mixed cuts. On the reached tracks intersect
// Base's outer start set, each Capture's set, and the starts required by
// current samples (j=0 requires its own; j>0 imposes no constraint). If
// exactly one set remains use capture, shown, or the start-set-only form.
// End and earlier versions are explicit; no equality test on numbers.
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
